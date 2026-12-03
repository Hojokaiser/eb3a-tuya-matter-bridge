#include "wifimgr.h"

#include <DNSServer.h>
#include <Preferences.h>
#include <WiFi.h>

#include "config.h"

#ifndef AP_SSID
#define AP_SSID "EB3A-Setup"
#endif
#ifndef AP_PASSWORD
#define AP_PASSWORD "eb3asetup"  // WPA2 needs at least 8 characters
#endif

namespace wifimgr {

static const uint32_t RETRY_MS = 15000;         // reconnect attempt interval
static const uint32_t HOTSPOT_AFTER_MS = 60000;  // no Wi-Fi this long -> start the setup hotspot
static const uint32_t HOTSPOT_OFF_AFTER_MS = 30000;  // back on Wi-Fi this long -> stop it
static const uint32_t SWITCH_TIMEOUT_MS = 25000;

static Preferences nv;
static String curSsid, curPass;   // network in use
static String newSsid, newPass;   // network being tried (switch request)
static bool switching = false;
static uint32_t switchStart = 0;
static bool ap = false;
static uint32_t lastTry = 0, downSince = 0, upSince = 0;
static String msg;
static uint32_t msgAt = 0;  // results of a switch are shown for 2 minutes
static DNSServer dns;
static bool scanRunning = false;

static void connectTo(const String& s, const String& p) {
  WiFi.disconnect();
#ifdef STATIC_IP
  // the bridge keeps the same address on the home network (so bookmarks and the API stay put)
  IPAddress ip, gw, sn, d1, d2;
  if (s == WIFI_SSID && strlen(STATIC_IP) && ip.fromString(STATIC_IP) && gw.fromString(STATIC_GATEWAY) &&
      sn.fromString(STATIC_SUBNET)) {
    d1.fromString(STATIC_DNS1);
    d2.fromString(STATIC_DNS2);
    WiFi.config(ip, gw, sn, d1, d2);
  } else {
    WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE);  // DHCP on any other network
  }
#endif
  WiFi.begin(s.c_str(), p.c_str());
  lastTry = millis();
}

static void startHotspot() {
  WiFi.mode(WIFI_AP_STA);  // keep trying the home Wi-Fi while the hotspot is up
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  dns.start(53, "*", WiFi.softAPIP());  // captive portal: every name -> the ESP32
  ap = true;
  msg = String("No Wi-Fi: setup hotspot ") + AP_SSID + " is on";
  Serial.printf("[WIFI] %s, page http://%s/\n", msg.c_str(), WiFi.softAPIP().toString().c_str());
}

static void stopHotspot() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  ap = false;
  Serial.println("[WIFI] back on Wi-Fi, setup hotspot off");
}

void begin() {
  nv.begin("wifi", false);
  curSsid = nv.getString("ssid", WIFI_SSID);
  curPass = nv.getString("pass", WIFI_PASSWORD);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(true);  // modem sleep is required for Wi-Fi + BLE coexistence
  connectTo(curSsid, curPass);
  downSince = millis();
  Serial.printf("[WIFI] connecting to '%s'...\n", curSsid.c_str());
}

bool staUp() { return WiFi.status() == WL_CONNECTED; }
bool apMode() { return ap; }

void requestConnect(const String& ssid, const String& pass) {
  newSsid = ssid;
  newPass = pass;
  switching = true;
  switchStart = millis();
  msg = "Connecting to " + ssid + "…";
  Serial.printf("[WIFI] trying '%s'\n", ssid.c_str());
  connectTo(newSsid, newPass);
}

void loop() {
  uint32_t now = millis();
  if (ap) dns.processNextRequest();

  if (switching) {
    if (staUp()) {
      switching = false;
      curSsid = newSsid;
      curPass = newPass;
      nv.putString("ssid", curSsid);
      nv.putString("pass", curPass);
      msg = "Connected to " + curSsid + " (IP " + WiFi.localIP().toString() + ")";
      msgAt = millis();
      Serial.printf("[WIFI] %s, saved\n", msg.c_str());
    } else if (now - switchStart > SWITCH_TIMEOUT_MS) {
      switching = false;
      msg = "Could not connect to " + newSsid + " (wrong password or out of range). Kept " + curSsid + ".";
      msgAt = millis();
      Serial.printf("[WIFI] %s\n", msg.c_str());
      connectTo(curSsid, curPass);
    }
    return;
  }

  if (staUp()) {
    if (!upSince) upSince = now;
    downSince = 0;
    if (ap && now - upSince > HOTSPOT_OFF_AFTER_MS) stopHotspot();
    if (msg.startsWith("No Wi-Fi")) msg = "";
    return;
  }

  upSince = 0;
  if (!downSince) downSince = now;
  if (now - lastTry > RETRY_MS) {
    Serial.printf("[WIFI] connecting to '%s'...\n", curSsid.c_str());
    connectTo(curSsid, curPass);
  }
  if (!ap && now - downSince > HOTSPOT_AFTER_MS) startHotspot();
}

void scanStart() {
  if (scanRunning) return;
  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);  // async
  scanRunning = true;
}

void scanResult(JsonObject o) {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    o["scanning"] = true;
    return;
  }
  scanRunning = false;
  JsonArray arr = o["networks"].to<JsonArray>();
  if (n < 0) return;
  // strongest entry per network name, strongest first
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (int j = 0; j < i; j++)
      if (WiFi.SSID(j) == s && WiFi.RSSI(j) >= WiFi.RSSI(i)) dup = true;
    if (dup) continue;
    JsonObject e = arr.add<JsonObject>();
    e["ssid"] = s;
    e["rssi"] = WiFi.RSSI(i);
    e["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
  }
}

void status(JsonObject net) {
  net["apMode"] = ap;
  net["apSsid"] = AP_SSID;
  net["switching"] = switching;
  if (msg.length() && msgAt && !switching && millis() - msgAt > 120000) msg = "";  // old switch result
  if (msg.length()) net["wifiMsg"] = msg;
  if (!staUp()) net["ssid"] = curSsid;
}

}  // namespace wifimgr
