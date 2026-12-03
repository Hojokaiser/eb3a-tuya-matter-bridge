#include "battery.h"

namespace battery {

static float avg(float old, uint16_t n, float v) {  // running average, history weight capped at 4
  if (n == 0) return v;
  float w = n < 4 ? (float)n : 4.0f;
  return (old * w + v) / (w + 1.0f);
}

bool Tracker::update(uint32_t nowMs, float soc, bool onBattery, float outputW, float batteryW) {
  if (batteryW < 0) batteryW = outputW;
  if (!onBattery) {
    active_ = false;  // charging or on grid: discharge stretch ends without a result
    return false;
  }
  if (!active_) {
    active_ = true;
    startSoc_ = soc;
    energyWh_ = 0;
    cellEnergyWh_ = 0;
    lastMs_ = nowMs;
    return false;
  }

  uint32_t dt = nowMs - lastMs_;
  lastMs_ = nowMs;
  if (dt > 120000) {  // gap (e.g. Bluetooth lost): restart the stretch
    startSoc_ = soc;
    energyWh_ = 0;
    cellEnergyWh_ = 0;
    return false;
  }
  if (outputW > 0) energyWh_ += outputW * (dt / 3600000.0f);
  if (batteryW > 0) cellEnergyWh_ += batteryW * (dt / 3600000.0f);

  float drop = startSoc_ - soc;
  if (drop < MIN_DROP_PERCENT) return false;

  capacityWh_ = avg(capacityWh_, count_, energyWh_ / (drop / 100.0f));
  if (count_ < 65535) count_++;
  cellWh_ = avg(cellWh_, cellCount_, cellEnergyWh_ / (drop / 100.0f));
  if (cellCount_ < 65535) cellCount_++;

  // Next measurement starts from here
  startSoc_ = soc;
  energyWh_ = 0;
  cellEnergyWh_ = 0;
  return true;
}

int Tracker::minutesRemaining(float soc, bool onBattery, float outputW) const {
  if (!onBattery || outputW < 1.0f) return -1;
  float cap = hasMeasurement() ? capacityWh_ : NOMINAL_WH;
  float minutes = cap * (soc / 100.0f) / outputW * 60.0f;
  if (minutes > 99999.0f) minutes = 99999.0f;
  return (int)(minutes + 0.5f);
}

}  // namespace battery
