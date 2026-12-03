#include "eb3a.h"

#include <stdio.h>
#include <string.h>

namespace eb3a {

static bool reg(uint16_t start, const uint8_t* d, size_t n, uint16_t r, uint16_t& out) {
  if (r < start) return false;
  size_t off = (size_t)(r - start) * 2;
  if (off + 2 > n) return false;
  out = (uint16_t(d[off]) << 8) | d[off + 1];
  return true;
}

// Version: two registers, first is the low word (warhammerkid VersionField).
static bool reg32(uint16_t start, const uint8_t* d, size_t n, uint16_t r, uint32_t& out) {
  uint16_t lo, hi;
  if (!reg(start, d, n, r, lo) || !reg(start, d, n, r + 1, hi)) return false;
  out = (uint32_t)lo | ((uint32_t)hi << 16);
  return true;
}

bool parse(uint16_t start, const uint8_t* d, size_t n, State& s) {
  uint16_t v;
  bool any = false;

  // Main status block
  if (reg(start, d, n, REG_DC_OUTPUT_ON, v) && start <= REG_DC_INPUT_POWER) {
    if (start <= REG_DEVICE_TYPE) {
      const uint8_t* p = d + (REG_DEVICE_TYPE - start) * 2;
      size_t k = 0;
      for (size_t i = 0; i < 12; i++) {
        char c = (char)p[i];
        if (c >= 0x20 && c < 0x7F) s.deviceType[k++] = c;
      }
      s.deviceType[k] = 0;
    }
    uint32_t lo, hi;
    if (reg32(start, d, n, REG_SERIAL, lo) && reg32(start, d, n, REG_SERIAL + 2, hi))
      s.serialNumber = (uint64_t)lo | ((uint64_t)hi << 32);
    reg32(start, d, n, REG_ARM_VERSION, s.armVersionRaw);
    reg32(start, d, n, REG_DSP_VERSION, s.dspVersionRaw);
    if (reg(start, d, n, REG_DC_INPUT_POWER, v)) s.dcInputW = v;
    if (reg(start, d, n, REG_AC_INPUT_POWER, v)) s.acInputW = v;
    if (reg(start, d, n, REG_AC_OUTPUT_POWER, v)) s.acOutputW = v;
    if (reg(start, d, n, REG_DC_OUTPUT_POWER, v)) s.dcOutputW = v;
    if (reg(start, d, n, REG_BATTERY_PERCENT, v)) s.batteryPercent = v;
    if (reg(start, d, n, REG_AC_OUTPUT_ON, v)) s.acOutputOn = v == 1;
    if (reg(start, d, n, REG_DC_OUTPUT_ON, v)) s.dcOutputOn = v == 1;
    if (reg(start, d, n, REG_GRID_PRESENT, v)) s.gridPresent = v == 1;
    s.valid = true;
    any = true;
  }

  if (reg(start, d, n, REG_CHARGE_STATE, v)) {
    s.chargeState = v;
    any = true;
  }

  // Details block
  bool gotAcV = reg(start, d, n, REG_AC_INPUT_VOLTAGE, v);
  if (gotAcV) s.acInputVoltageRaw = v;
  bool gotDcV = reg(start, d, n, REG_DC_INPUT_VOLTAGE, v);
  if (gotDcV) s.dcInputVoltageRaw = v;
  if (gotAcV && gotDcV) s.validDetails = true;
  any |= gotAcV || gotDcV;

  // Battery pack block
  if (reg(start, d, n, REG_PACK_VOLTAGE, v)) {
    s.packVoltageRaw = v;
    s.validPack = true;
    any = true;
  }

  // Controls
  if (reg(start, d, n, REG_LED_MODE, v)) {
    s.ledMode = v;
    any = true;
  }
  if (reg(start, d, n, REG_POWER_LIFTING, v) && start >= 3060) {
    s.powerLiftingOn = v == 1;
    if (reg(start, d, n, REG_ECO_ON, v)) s.ecoOn = v == 1;
    if (reg(start, d, n, REG_ECO_SHUTDOWN, v)) s.ecoShutdown = v;
    if (reg(start, d, n, REG_CHARGING_MODE, v)) s.chargingMode = v;
    s.validControls = s.ledMode != LED_INVALID;
    any = true;
  }
  return any;
}

float acInputVolts(uint16_t raw) { return raw >= 1000 ? raw / 10.0f : (float)raw; }

float dcInputVolts(uint16_t raw) { return raw / 100.0f; }

float packVolts(const State& s) {
  if (!s.validPack) return 0;
  float v = s.packVoltageRaw / 100.0f;
  return (v >= 18.0f && v <= 30.0f) ? v : 0;
}

float amps(uint16_t watts, float volts, float minVolts) {
  if (volts < minVolts || watts == 0) return 0.0f;
  return watts / volts;
}

void versionString(uint32_t raw, char* buf, size_t len) {
  snprintf(buf, len, "%lu.%02lu", (unsigned long)(raw / 100), (unsigned long)(raw % 100));
}

static const char* const LED_NAMES[] = {nullptr, "low", "high", "sos", "off"};
static const char* const CHARGE_NAMES[] = {"standard", "silent", "turbo"};

const char* ledModeName(uint16_t v) { return (v >= 1 && v <= 4) ? LED_NAMES[v] : nullptr; }

int ledModeFromName(const char* name) {
  if (!name) return -1;
  for (int i = 1; i <= 4; i++)
    if (strcmp(name, LED_NAMES[i]) == 0) return i;
  return -1;
}

const char* chargingModeName(uint16_t v) { return v <= 2 ? CHARGE_NAMES[v] : nullptr; }

int chargingModeFromName(const char* name) {
  if (!name) return -1;
  for (int i = 0; i <= 2; i++)
    if (strcmp(name, CHARGE_NAMES[i]) == 0) return i;
  return -1;
}

static const char* const ECO_NAMES[] = {nullptr, "1h", "2h", "3h", "4h"};

const char* ecoShutdownName(uint16_t v) { return (v >= 1 && v <= 4) ? ECO_NAMES[v] : nullptr; }

int ecoShutdownFromName(const char* name) {
  if (!name) return -1;
  for (int i = 1; i <= 4; i++)
    if (strcmp(name, ECO_NAMES[i]) == 0) return i;
  return -1;
}

bool gridConnected(const State& s) {
  // Voltage is the reliable signal; input watts can be 0 when the battery is full.
  return s.gridPresent == 1 || (s.validDetails && acInputVolts(s.acInputVoltageRaw) >= 80.0f) || s.acInputW > 0;
}

const char* chargeStatus(const State& s) {
  bool charging = s.chargeState == 1 ||
                  (s.chargeState == 0xFFFF && s.acInputW + s.dcInputW > s.acOutputW + s.dcOutputW + 5);
  if (charging && s.batteryPercent < 100) return "charging";
  bool in = gridConnected(s) || s.dcInputW > 0;
  if (!in) return "battery";
  return s.batteryPercent >= 99 ? "full" : "grid";
}

}  // namespace eb3a
