// Wi-Fi manager: stored credentials (changeable from the web page), safe switching with automatic
// fall-back to the previous network, and a setup hotspot when no known Wi-Fi can be reached.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace wifimgr {

void begin();     // load credentials (NVS, else config.h) and start connecting
void loop();      // reconnects, starts/stops the setup hotspot, finishes a requested switch
bool staUp();     // connected to the home Wi-Fi
bool apMode();    // setup hotspot running (EB3A-Setup)

// Try another network. Saved only if it connects within ~25 s; otherwise the old one is restored.
void requestConnect(const String& ssid, const String& pass);

void scanStart();             // start an asynchronous scan of nearby networks
void scanResult(JsonObject o);  // {scanning} or {networks:[{ssid,rssi,secure}]}
void status(JsonObject net);  // adds apMode, apSsid, wifiMsg, switching to /api/state "net"

}  // namespace wifimgr
