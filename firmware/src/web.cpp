#include "web.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <mdns.h>

#if __has_include("config.h")
#include "config.h"
#endif
#include <LittleFS.h>
#include <WebServer.h>
#include <base64.h>
#include <WiFi.h>

#include "dashboard_gz.h"    // the Tuya panel page, built by bluetti-tuya-panel/web/build.mjs
static const char MATTER_PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>EB3A bridge - Matter</title><style>
body{font-family:system-ui,sans-serif;margin:0;padding:16px;background:#f5f5f7;color:#1d1d1f}
.c{max-width:440px;margin:0 auto;background:#fff;border-radius:14px;padding:18px;box-shadow:0 1px 4px #0001}
h1{font-size:20px;margin:0 0 4px}p{line-height:1.45}.m{color:#6e6e73;font-size:14px}
.code{font:600 28px ui-monospace,monospace;letter-spacing:2px;text-align:center;background:#f5f5f7;border-radius:10px;padding:12px;margin:12px 0}
a.b,button{display:block;width:100%;box-sizing:border-box;text-align:center;border:0;border-radius:10px;padding:12px;font-size:16px;margin:8px 0;text-decoration:none;cursor:pointer}
a.b{background:#0a84ff;color:#fff}button{background:#ff3b30;color:#fff}ol{padding-left:20px;line-height:1.6}
.ok{color:#248a3d;font-weight:600}.no{color:#c93400;font-weight:600}</style></head><body><div class="c">
<h1>Matter (Google Home)</h1><p class="m" id="st">Loading...</p>
<div id="pair" style="display:none"><p>Pairing code</p><div class="code" id="code"></div>
<a class="b" id="qr" target="_blank" rel="noopener">Show QR code</a>
<ol><li>Google Home app: <b>+</b> &rarr; <b>Device</b> &rarr; <b>New device</b> &rarr; <b>Matter-enabled device</b>.</li>
<li>Scan the QR code, or choose <b>Set up without QR code</b> and type the pairing code.</li>
<li>Your phone must be on the same Wi-Fi as the bridge. Pairing works over Wi-Fi (Bluetooth stays with the EB3A).</li>
<li>Name the three devices <b>AC</b>, <b>DC + USB</b> and <b>Light</b> (in that order).</li></ol></div>
<div id="paired" style="display:none"><p>To add it to Google Home again, first remove it there, then press:</p>
<button id="forget">Forget Matter pairing</button>
<p class="m">Clears only the Matter pairing (Wi-Fi, Tuya, schedules stay). The bridge restarts and shows a pairing code here.</p></div>
<p class="m"><a href="/">&larr; Back to the bridge</a></p></div><script>
function load(){fetch('/api/matter').then(r=>r.json()).then(d=>{
st.innerHTML=d.paired?'<span class="ok">Paired</span> with '+d.fabrics+' controller'+(d.fabrics==1?'':'s')+'.':(d.window?'<span class="no">Not paired</span>: pairing window open (15 minutes from opening this page).':'<span class="no">Not paired</span>: opening the pairing window...');
if(!d.paired&&!d.window){fetch('/api/matter',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'action=open'}).then(()=>setTimeout(load,1500))}
pair.style.display=d.paired?'none':'block';paired.style.display=d.paired?'block':'none';
code.textContent=(d.code||'').replace(/^(\d{4})(\d{3})(\d{4})$/,'$1-$2-$3');qr.href=d.qr||'#';}).catch(()=>{st.textContent='Bridge not reachable.'})}
forget.onclick=()=>{if(!confirm('Forget the Matter pairing? Google Home loses the devices until you add them again.'))return;
st.textContent='Forgetting... the bridge restarts (about 20 s).';fetch('/api/matter',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'action=forget'});
setTimeout(load,20000)};load();
</script></body></html>)HTML";
#include "dashboard_classic_gz.h"  // previous hand-written dashboard (/classic), gzipped from dashboard_html.h
#include "eb3a_image.h"
#include "gsheet.h"
#include "history.h"
#include "wifimgr.h"

// main.cpp: choosing the BLUETTI unit
void bleListStart();
void rawJson(JsonObject o);  // main.cpp: raw EB3A registers (diagnostic)
// main.cpp: Tuya device credentials
void tuyaInfo(JsonObject o);
bool tuyaSave(const String& pid, const String& id, const String& secret, const String& host, String& err);
void bleListResult(JsonObject o);
void bleSetTarget(const String& mac);
#if __has_include("tuya_qr.h")
#include "tuya_qr.h"  // pairing QR for the Tuya app (device-specific, not in git)
const char* tuyaOwnerMac() {
#ifdef TUYA_OWNER_MAC
  return TUYA_OWNER_MAC;
#else
  return nullptr;
#endif
}
#else
const char* tuyaOwnerMac() { return nullptr; }
#endif

static WebServer server(80);
static bool started = false;

static void sendJson(int code, JsonDocument& doc) {
  String out;
  serializeJson(doc, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", out);
}

// "/": the same page as the Tuya app panel (gzip, every current browser accepts it)
static void handleRoot() {
  server.sendHeader("Cache-Control", "no-cache");
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html; charset=utf-8", (const char*)DASHBOARD_GZ, DASHBOARD_GZ_LEN);
}

static void handleClassic() {
  server.sendHeader("Cache-Control", "no-cache");
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html; charset=utf-8", (const char*)DASHBOARD_CLASSIC_GZ, DASHBOARD_CLASSIC_GZ_LEN);
}

static void handleState() {
  JsonDocument doc;
  webFillState(doc);
  sendJson(200, doc);
}

static void handleSet() {
  JsonDocument doc;
  String key = server.arg("key"), value = server.arg("value");
  bool ok = key.length() && webApplySetting(key, value);
  doc["ok"] = ok;
  if (!ok) doc["error"] = "unknown setting or value";
  sendJson(ok ? 200 : 400, doc);
}

static void handleDays() {
  uint32_t days[64];
  size_t n = history::listDays(days, 64);
  JsonDocument doc;
  JsonArray arr = doc["days"].to<JsonArray>();
  for (size_t i = 0; i < n; i++) arr.add(days[i]);
  size_t used, total;
  history::usage(used, total);
  doc["usedBytes"] = used;
  doc["totalBytes"] = total;
  sendJson(200, doc);
}

// Raw 16-byte records of one day (see history.h); the page decodes them.
static void handleHistory() {
  uint32_t day = strtoul(server.arg("day").c_str(), nullptr, 10);
  char path[24];
  history::dayPath(day, path, sizeof(path));
  File f = LittleFS.open(path, FILE_READ);
  if (!f) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/octet-stream", "");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(f, "application/octet-stream");
  f.close();
}

static void handleSheetGet() {
  JsonDocument doc;
  gsheet::status(doc.to<JsonObject>());
  sendJson(200, doc);
}

// POST url=<Apps Script web app URL> (empty to unlink), or action=send
static void handleSheetPost() {
  if (server.hasArg("action") && server.arg("action") == "send") {
    gsheet::sendNow();
  } else if (server.hasArg("url")) {
    String u = server.arg("url");
    u.trim();
    if (u.length() && !u.startsWith("https://script.google.com/")) {
      JsonDocument e;
      e["ok"] = false;
      e["error"] = "the link must start with https://script.google.com/";
      sendJson(400, e);
      return;
    }
    gsheet::setUrl(u);
  }
  handleSheetGet();
}

void webBegin() {
  if (started) return;
  server.on("/api/gsheet", HTTP_GET, handleSheetGet);
  server.on("/api/gsheet", HTTP_POST, handleSheetPost);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/classic", HTTP_GET, handleClassic);
  server.on("/eb3a.png", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "max-age=604800");
    server.send_P(200, "image/png", (const char*)EB3A_PNG, EB3A_PNG_LEN);
  });
  server.on("/api/state", HTTP_GET, handleState);
  // Matter pairing (Google Home): code, QR link, and "forget" to pair again
  server.on("/matter", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "no-cache");
    server.send_P(200, "text/html; charset=utf-8", MATTER_PAGE);
  });
  server.on("/api/matter", HTTP_GET, [] {
    JsonDocument d;
    matterInfo(d.to<JsonObject>());
    sendJson(200, d);
  });
  server.on("/api/matter", HTTP_POST, [] {
    JsonDocument d;
    if (server.arg("action") == "open") {
      d["ok"] = matterOpenWindow();
      if (!d["ok"]) d["error"] = "already paired: forget the pairing first";
      sendJson(200, d);
      return;
    }
    if (server.arg("action") != "forget") {
      d["ok"] = false;
      d["error"] = "action must be open or forget";
      sendJson(400, d);
      return;
    }
    d["ok"] = true;
    sendJson(200, d);
    delay(300);
    matterForget();
  });
  server.on("/api/r16", HTTP_GET, [] {  // study: register 16/41 against energy totals (CSV)
    File f = LittleFS.open("/r16.csv", FILE_READ);
    server.sendHeader("Cache-Control", "no-store");
    if (!f) {
      server.send(200, "text/plain", "");
      return;
    }
    server.streamFile(f, "text/plain");
    f.close();
  });
  server.on("/api/raw/log", HTTP_GET, [] {  // capture: ?f=old for the previous file
    File f = LittleFS.open(server.arg("f") == "old" ? "/raw.old" : "/raw.bin", FILE_READ);
    server.sendHeader("Cache-Control", "no-store");
    if (!f) {
      server.send(200, "application/octet-stream", "");
      return;
    }
    server.streamFile(f, "application/octet-stream");
    f.close();
  });
  server.on("/api/raw", HTTP_GET, [] {  // diagnostic: every raw EB3A register read (10..98)
    JsonDocument d;
    rawJson(d.to<JsonObject>());
    sendJson(200, d);
  });
  server.on("/api/set", HTTP_POST, handleSet);
  // POST reg=3062&value=1 : write one EB3A register (3000..3066, not 3060). GET ?reg=3062 reads it.
  server.on("/api/reg", HTTP_POST, [] {
    JsonDocument d;
    long reg = server.arg("reg").toInt(), value = server.hasArg("value") ? server.arg("value").toInt() : -1;
    bool ok = webWriteRegister(reg, value);
    d["ok"] = ok;
    if (!ok) d["error"] = "register must be 3000..3066 (not 3060) and value 0..65535";
    sendJson(ok ? 200 : 400, d);
  });
  server.on("/api/schedules", HTTP_GET, [] {
    JsonDocument d;
    d["schedules"] = schedulesText();
    sendJson(200, d);
  });
  server.on("/api/schedules", HTTP_POST, [] {  // list=<whole list>, replaces all schedules
    JsonDocument d;
    bool ok = setSchedules(server.arg("list"), "page");
    d["ok"] = ok;
    if (!ok) d["error"] = "invalid schedule list";
    d["schedules"] = schedulesText();
    sendJson(ok ? 200 : 400, d);
  });
  server.on("/api/days", HTTP_GET, handleDays);
  // Wi-Fi: nearby networks, and switching to another one (kept only if it connects)
  server.on("/api/wifi/scan", HTTP_GET, [] {
    if (server.arg("start") == "1") wifimgr::scanStart();
    JsonDocument d;
    wifimgr::scanResult(d.to<JsonObject>());
    sendJson(200, d);
  });
  server.on("/api/ble/scan", HTTP_GET, [] {
    if (server.arg("start") == "1") bleListStart();
    JsonDocument d;
    bleListResult(d.to<JsonObject>());
    sendJson(200, d);
  });
  server.on("/api/ble", HTTP_POST, [] {
    JsonDocument d;
    String mac = server.arg("mac");
    if (mac != "auto" && mac.length() != 17) {
      d["ok"] = false;
      d["error"] = "choose a unit or Automatic";
      sendJson(400, d);
      return;
    }
    bleSetTarget(mac);
    d["ok"] = true;
    sendJson(200, d);
  });
  server.on("/api/wifi", HTTP_POST, [] {
    String ssid = server.arg("ssid");
    ssid.trim();
    JsonDocument d;
    if (!ssid.length() || ssid.length() > 32 || server.arg("pass").length() > 63) {
      d["ok"] = false;
      d["error"] = "enter a network name (and a password of up to 63 characters)";
      sendJson(400, d);
      return;
    }
    wifimgr::requestConnect(ssid, server.arg("pass"));
    d["ok"] = true;
    sendJson(200, d);
  });
#ifdef TUYA_QR_PNG_LEN
  server.on("/tuya-qr.png", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "max-age=86400");
    server.send_P(200, "image/png", (const char*)TUYA_QR_PNG, TUYA_QR_PNG_LEN);
  });
#endif
  // which Tuya device this is; the stored QR only when it is the device that QR belongs to
  server.on("/api/pairing", HTTP_GET, [] {
    JsonDocument d;
    tuyaInfo(d.to<JsonObject>());
    d["mine"] = false;
#ifdef TUYA_QR_DEVICE_ID
    {
      // the stored QR binds TUYA_QR_DEVICE_ID: show it only while the bridge is that device
      String id = d["deviceId"].as<String>();
      const char* owner = tuyaOwnerMac();
      bool ownerBoard = !owner || WiFi.macAddress().equalsIgnoreCase(owner);
      d["mine"] = id == TUYA_QR_DEVICE_ID;
      if (!id.length() && ownerBoard) d["suggestId"] = TUYA_QR_DEVICE_ID;  // owner board: only the secret is missing
    }
#endif
#ifdef TUYA_QR_PNG_LEN
    if (d["mine"]) {
      d["qr"] = "/tuya-qr.png";
      d["bindCode"] = TUYA_BIND_CODE;
      // the picture itself, so the page needs no second request (the server answers one at a time)
      static String dataUri;
      if (!dataUri.length()) {
        uint8_t buf[TUYA_QR_PNG_LEN];
        memcpy_P(buf, TUYA_QR_PNG, TUYA_QR_PNG_LEN);
        dataUri = "data:image/png;base64," + base64::encode(buf, TUYA_QR_PNG_LEN);
      }
      d["qrData"] = dataUri;
    }
#endif
    sendJson(200, d);
  });
  // register this bridge as your own Tuya device; it restarts to connect with it
  server.on("/api/tuya", HTTP_POST, [] {
    JsonDocument d;
    String err;
    if (!tuyaSave(server.arg("pid"), server.arg("id"), server.arg("secret"), server.arg("host"), err)) {
      d["ok"] = false;
      d["error"] = err;
      sendJson(400, d);
      return;
    }
    d["ok"] = true;
    sendJson(200, d);
    delay(500);
    ESP.restart();
  });
  server.on("/api/history", HTTP_GET, handleHistory);
  server.onNotFound([] {
    // setup hotspot: send phones' "is there internet?" checks to the page, so it opens by itself
    if (wifimgr::apMode()) {
      server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
      server.send(302, "text/plain", "");
      return;
    }
    server.send(404, "text/plain", "not found");
  });
  server.begin();
  // Matter already runs mDNS (with its own host name): only add the web page to it
  if (mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0) != ESP_OK && MDNS.begin("eb3a"))
    MDNS.addService("http", "tcp", 80);

#ifdef OTA_PASSWORD
  // Wi-Fi firmware updates (espota). The hostname is also advertised over mDNS.
  ArduinoOTA.setHostname("eb3a");
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.setMdnsEnabled(false);  // MDNS already started above
  ArduinoOTA.onStart([] { Serial.println("[OTA] update starting"); });
  ArduinoOTA.onEnd([] { Serial.println("[OTA] update done, rebooting"); });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("[OTA] error %u\n", e); });
  ArduinoOTA.begin();
#endif
  started = true;
}

void webLoop() {
  if (!started) return;
  server.handleClient();
#ifdef OTA_PASSWORD
  ArduinoOTA.handle();
#endif
}
