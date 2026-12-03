// Upload of 1-minute samples to a Google Sheet through an Apps Script web app (gsheet/Code.gs).
// Rows are queued in RAM and sent in batches; the web app URL is stored in NVS (set on the dashboard).
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace gsheet {

struct Row {
  uint32_t epoch;
  uint8_t soc;
  bool grid, acOn, dcOn;
  uint16_t acInW, solarW, acOutW, dcOutW;
  float acInV, solarV;
  int16_t remainingMin;  // -1 = not on battery
};

void begin();                  // load URL from NVS
void setUrl(const String& url);  // "" disables
String url();
void queue(const Row& r);      // called once a minute
// Every 10 minutes: all raw EB3A registers (0..209, 3000..3066; 0xFFFF = never read) plus a few bridge
// values, for the sheet's "API" tab. Copied, so the caller's buffer can change afterwards.
static const uint16_t API_REGS = 277;
void queueApi(uint32_t epoch, const uint16_t* regs, const char* chargeStatus, float whIn, float whOut,
              uint8_t healthPct, uint16_t capacityWh);
// Sends a batch every SEND_INTERVAL_MS (or when asked). The ESP32 has room for only one TLS session
// next to Bluetooth, so releaseTls() is called first to close the Tuya MQTT link; main reconnects it.
void loop(void (*releaseTls)());
void sendNow();                // request an immediate send
void status(JsonObject o);     // for the dashboard

}  // namespace gsheet
