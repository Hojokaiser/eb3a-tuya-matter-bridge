#include "gsheet.h"

#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#if __has_include("config.h")
#include "config.h"
#endif
#ifndef GSHEET_TOKEN
#define GSHEET_TOKEN ""
#endif

namespace gsheet {

static const uint32_t SEND_INTERVAL_MS = 15UL * 60UL * 1000UL;
static const size_t QUEUE_MAX = 180;  // 3 hours of rows if the internet is down

static Preferences prefs;
static String webUrl;
static Row q[QUEUE_MAX];
static size_t qLen = 0;
static uint32_t lastSendMs = 0;
static bool sendRequested = false;
static String lastResult = "not sent yet";
static String lastTime;
static uint32_t sentTotal = 0, dropped = 0;

// "API" tab snapshots (10-minute register dumps); 6 kept = 1 hour if the internet is down
struct ApiRow {
  uint32_t epoch;
  uint16_t regs[API_REGS];
  char status[10];
  float whIn, whOut;
  uint8_t health;
  uint16_t capWh;
};
static const size_t API_MAX = 6;
static const size_t API_PER_SEND = 2;  // keeps the request body small (RAM)
static ApiRow aq[API_MAX];
static size_t aLen = 0;
static uint32_t apiSent = 0, apiDropped = 0;
static String apiResult = "nothing sent yet";

void begin() {
  prefs.begin("gsheet", false);
  webUrl = prefs.getString("url", "");
}

void setUrl(const String& u) {
  webUrl = u;
  webUrl.trim();
  prefs.putString("url", webUrl);
  lastResult = webUrl.length() ? "link saved, first upload within 15 minutes" : "disabled";
  if (webUrl.length()) sendRequested = true;
}

String url() { return webUrl; }

void queue(const Row& r) {
  if (!webUrl.length()) return;
  if (qLen == QUEUE_MAX) {  // drop the oldest row
    memmove(q, q + 1, sizeof(Row) * (QUEUE_MAX - 1));
    qLen--;
    dropped++;
  }
  q[qLen++] = r;
}

void queueApi(uint32_t epoch, const uint16_t* regs, const char* chargeStatus, float whIn, float whOut,
              uint8_t healthPct, uint16_t capacityWh) {
  if (!webUrl.length()) return;
  if (aLen == API_MAX) {
    memmove(aq, aq + 1, sizeof(ApiRow) * (API_MAX - 1));
    aLen--;
    apiDropped++;
  }
  ApiRow& a = aq[aLen++];
  a.epoch = epoch;
  memcpy(a.regs, regs, sizeof(a.regs));
  strlcpy(a.status, chargeStatus ? chargeStatus : "", sizeof(a.status));
  a.whIn = whIn;
  a.whOut = whOut;
  a.health = healthPct;
  a.capWh = capacityWh;
}

// One snapshot as text: "epoch,status,whIn,whOut,health,capWh,r0,r1,...", empty where never read.
static String apiLine(const ApiRow& a) {
  String s;
  s.reserve(1400);
  s += a.epoch;
  s += ',';
  s += a.status;
  s += ',';
  s += String(a.whIn, 1);
  s += ',';
  s += String(a.whOut, 1);
  s += ',';
  s += a.health;
  s += ',';
  s += a.capWh;
  for (uint16_t k = 0; k < API_REGS; k++) {
    s += ',';
    if (a.regs[k] != 0xFFFF) s += a.regs[k];
  }
  return s;
}

void sendNow() { sendRequested = true; }

static String nowText() {
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  char b[24];
  strftime(b, sizeof(b), "%Y-%m-%d %H:%M", &t);
  return String(b);
}

static float r2(float v) { return roundf(v * 100.0f) / 100.0f; }

// POST the queued rows; Apps Script answers 302 -> GET the Location for the JSON result.
static bool sendBatch(size_t n, size_t na) {
  JsonDocument doc;
  doc["token"] = GSHEET_TOKEN;
  JsonArray rows = doc["rows"].to<JsonArray>();
  for (size_t i = 0; i < n; i++) {
    const Row& r = q[i];
    JsonArray a = rows.add<JsonArray>();
    a.add(r.epoch);
    a.add(r.soc);
    a.add(r.grid ? "grid" : "battery");
    a.add(r.acInW);
    a.add(r2(r.acInV));
    a.add(r2(r.acInV > 50 ? r.acInW / r.acInV : 0));
    a.add(r.solarW);
    a.add(r2(r.solarV));
    a.add(r2(r.solarV > 1 ? r.solarW / r.solarV : 0));
    a.add(r.acOutW);
    a.add(r.dcOutW);
    a.add(r.acOn);
    a.add(r.dcOn);
    if (r.remainingMin >= 0) a.add(r.remainingMin); else a.add("");
  }
  if (na) {  // registers 0..209 then 3000..3066, in that order
    JsonArray api = doc["api"].to<JsonArray>();
    for (size_t i = 0; i < na; i++) api.add(apiLine(aq[i]));
  }
  String body;
  serializeJson(doc, body);
  doc.clear();

  const uint32_t heapBefore = ESP.getFreeHeap(), blockBefore = ESP.getMaxAllocHeap();
  WiFiClientSecure tls;
  tls.setInsecure();  // Google's certificate is public; the token protects the sheet
  tls.setHandshakeTimeout(20);
  // open the TLS session first (HTTPClient then reuses it); retry once, the handshake is RAM-hungry
  if (!tls.connect("script.google.com", 443) && !tls.connect("script.google.com", 443)) {
    char e[80] = "";
    tls.lastError(e, sizeof(e));
    lastResult = String("could not reach Google (") + e + "), free RAM " + String(heapBefore / 1024) +
                 " KB, largest block " + String(blockBefore / 1024) + " KB";
    return false;
  }
  HTTPClient http;
  http.setTimeout(15000);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  const char* headers[] = {"Location"};
  http.collectHeaders(headers, 1);
  if (!http.begin(tls, webUrl)) {
    lastResult = "bad link";
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(body);
  String location = http.header("Location");
  String resp = (code == 200) ? http.getString() : "";
  http.end();

  tls.stop();  // free the first TLS session before opening the second one

  if (code == 302 && location.length()) {  // normal Apps Script flow: doPost has already run
    // The redirect only carries the JSON reply. If RAM is too short for a second TLS session,
    // count the rows as sent anyway (the script already appended them; resending would duplicate).
    WiFiClientSecure tls2;
    tls2.setInsecure();
    tls2.setHandshakeTimeout(20);
    HTTPClient h2;
    h2.setTimeout(15000);
    if (h2.begin(tls2, location)) {
      int c2 = h2.GET();
      if (c2 == 200) {
        code = 200;
        resp = h2.getString();
      } else {
        h2.end();
        lastResult = "ok, " + String(n) + " rows (reply not read)";
        return true;
      }
      h2.end();
    }
  }
  if (code != 200) {
    char tlsErr[80] = "";
    tls.lastError(tlsErr, sizeof(tlsErr));
    lastResult = "HTTP error " + String(code) + (tlsErr[0] ? String(" (") + tlsErr + ")" : String("")) +
                 ", free RAM before " + String(heapBefore / 1024) + " KB, largest block " +
                 String(blockBefore / 1024) + " KB";
    return false;
  }
  JsonDocument r;
  if (deserializeJson(r, resp) || !r["ok"].as<bool>()) {
    String err = r["error"] | String("unexpected reply (is the script deployed for 'Anyone'?)");
    lastResult = "rejected: " + err;
    return false;
  }
  lastResult = "ok, " + String(n) + " rows";
  if (na) apiResult = r["apiAdded"].is<int>() ? "ok, " + String(r["apiAdded"].as<int>()) + " snapshots"
                                             : String("sheet script is the old version: update Code.gs");
  return true;
}

void loop(void (*releaseTls)()) {
  if (!webUrl.length() || WiFi.status() != WL_CONNECTED || (!qLen && !aLen)) return;
  if (!sendRequested && millis() - lastSendMs < SEND_INTERVAL_MS) return;
  sendRequested = false;
  lastSendMs = millis();
  size_t n = qLen > 60 ? 60 : qLen;  // at most 60 rows per request
  size_t na = aLen > API_PER_SEND ? API_PER_SEND : aLen;
  Serial.printf("[SHEET] sending %u rows, %u register snapshots\n", (unsigned)n, (unsigned)na);
  if (releaseTls) releaseTls();
  bool ok = sendBatch(n, na);
  lastTime = nowText();
  Serial.printf("[SHEET] %s\n", lastResult.c_str());
  if (ok) {
    memmove(q, q + n, sizeof(Row) * (qLen - n));
    qLen -= n;
    sentTotal += n;
    memmove(aq, aq + na, sizeof(ApiRow) * (aLen - na));
    aLen -= na;
    apiSent += na;
    if (qLen || aLen) sendRequested = true;  // catch up on the backlog
  }
}

void status(JsonObject o) {
  o["linked"] = webUrl.length() > 0;
  o["url"] = webUrl;
  o["queued"] = qLen;
  o["sent"] = sentTotal;
  o["dropped"] = dropped;
  o["last"] = lastResult;
  o["lastTime"] = lastTime;
  o["apiQueued"] = aLen;
  o["apiSent"] = apiSent;
  o["apiDropped"] = apiDropped;
  o["apiLast"] = apiResult;
}

}  // namespace gsheet
