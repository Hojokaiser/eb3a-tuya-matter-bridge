// Battery runtime estimate and measured usable capacity for the EB3A.
// Pure C++ (no Arduino deps) so it can be unit-tested on a PC.
#pragma once
#include <stdint.h>

namespace battery {

// BLUETTI EB3A spec sheet: 268.8 Wh LiFePO4.
static const float NOMINAL_WH = 268.8f;
// A measurement needs at least this many percentage points of uninterrupted discharge.
static const float MIN_DROP_PERCENT = 10.0f;

class Tracker {
 public:
  // Call after every status poll. nowMs = millis(); onBattery = no grid and no solar input;
  // outputW = AC + DC output watts; batteryW = what the battery itself delivers for that output
  // (output plus inverter / converter losses, see batteryDrawW in main.cpp; < 0 = same as outputW).
  // Returns true when a new capacity measurement completed.
  bool update(uint32_t nowMs, float socPercent, bool onBattery, float outputW, float batteryW = -1);

  // Minutes left at the current output, or -1 when not running on battery / no load.
  int minutesRemaining(float socPercent, bool onBattery, float outputW) const;

  // Usable capacity in Wh at the outlets (measured if available, else 0): what you can actually use,
  // so it includes inverter losses. Used for "time left".
  float capacityWh() const { return capacityWh_; }
  // Health: energy the battery itself delivered per 100 %, against the 268.8 Wh rating. Inverter
  // losses are added back, so a healthy pack no longer looks worn just because the inverter wastes
  // some energy. Falls back to the outlet figure until a measurement with losses exists. Max 100 %.
  float healthPercent() const {
    float wh = cellWh_ > 0 ? cellWh_ : capacityWh_;
    float pct = wh > 0 ? wh / NOMINAL_WH * 100.0f : 0;
    return pct > 100.0f ? 100.0f : pct;
  }
  float cellWh() const { return cellWh_; }
  bool hasMeasurement() const { return capacityWh_ > 0; }
  uint16_t measurements() const { return count_; }

  // Restore a saved measurement (from flash).
  void restore(float capacityWh, uint16_t count, float cellWh = 0, uint16_t cellCount = 0) {
    capacityWh_ = capacityWh;
    count_ = count;
    cellWh_ = cellWh;
    cellCount_ = cellCount;
  }
  uint16_t cellMeasurements() const { return cellCount_; }

  // Current discharge session (for logging)
  bool inSession() const { return active_; }
  float sessionWh() const { return energyWh_; }
  float sessionDrop(float socPercent) const { return active_ ? startSoc_ - socPercent : 0; }

 private:
  bool active_ = false;
  float startSoc_ = 0;
  float energyWh_ = 0;   // at the outlets
  float cellEnergyWh_ = 0;  // from the battery (with losses)
  uint32_t lastMs_ = 0;
  float capacityWh_ = 0;
  uint16_t count_ = 0;
  float cellWh_ = 0;
  uint16_t cellCount_ = 0;
};

}  // namespace battery
