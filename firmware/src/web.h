// Local dashboard: http://<esp32-ip>/ or http://eb3a.local/ on the home network.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

void webBegin();
void webLoop();

// Implemented in main.cpp
void webFillState(JsonDocument& doc);                       // live values for /api/state
bool webApplySetting(const String& key, const String& value);  // controls from /api/set
bool setSchedules(const String& text, const char* from);     // /api/schedules (see schedule.h)
const String& schedulesText();
bool webWriteRegister(long reg, long value);  // /api/reg, 3000..3066 except 3060
void matterInfo(JsonObject o);  // /api/matter: paired, pairing code, QR link
void matterForget();            // /api/matter action=forget: clears the Matter pairing, restarts
bool matterOpenWindow();        // /api/matter action=open: pairing window for 15 min (Wi-Fi)
