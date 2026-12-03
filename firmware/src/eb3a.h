// BLUETTI EB3A register map (plaintext BLE protocol).
//
// Sources (checked against each other):
//  * warhammerkid/bluetti_mqtt  bluetti_mqtt/core/devices/eb3a.py + struct.py
//  * Patrick762/bluetti-bt-lib  bluetti_bt_lib/devices/eb3a.py
//  * mariolukas/Bluetti_ESP32_Bridge and ytmytm/Bluetti_ESP32_Bridge DEVICE_EB3A.h
//
//  10..15  device_type (ASCII)          36 dc_input_power W   37 ac_input_power W
//  23..24  arm_version (low word first, /100)                 38 ac_output_power W
//  25..26  dsp_version (same format)                          39 dc_output_power W
//  43      total_battery_percent        48 ac_output_on       49 dc_output_on
//  77      ac_input_voltage  (0.1 V per warhammerkid/Patrick762/mariolukas;
//                             whole volts per ytmytm on a real unit -> autodetect)
//  86      dc_input_voltage  (0.01 V per warhammerkid/Patrick762/ytmytm)
//  Controls (read + write): 3007 AC out, 3008 DC out, 3034 LED mode,
//    3060 power off (not exposed), 3063 eco on, 3064 eco shutdown,
//    3065 charging mode, 3066 power lifting.
//  Polling (warhammerkid): (10,40) (70,21) (3034,1) (3060,7).
//  There is no power_generation and no current (amps) register for EB3A.
//  Not in any of the sources above, found by testing on a real EB3A (2026-11-24, ARM 2063.03 / DSP 2052.11):
//    45 (and 47) = 1 while grid power is plugged in, 0 otherwise;
//    53 = 1 while the battery is charging, 2 when full or not charging.
//  No register holds AC frequency, AC output volts or amps (all ranges 1..209 and 3000..3066 checked).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace eb3a {

struct Block {
  uint16_t start, count;
};
// (91, 8): pack_num_max (91) .. pack_voltage (98). Pack voltage is only in commented-out
// code of ytmytm/giovanne123, so it is shown only when plausible (see packVolts()).
// (50, 4): reg 53, charging state (found by testing, see above)
static const Block POLL_BLOCKS[] = {{10, 40}, {50, 4}, {70, 21}, {91, 8}, {3034, 1}, {3060, 7}};
static const size_t POLL_BLOCK_COUNT = sizeof(POLL_BLOCKS) / sizeof(POLL_BLOCKS[0]);
static const uint16_t POLL_START = 10;  // main status block
static const uint16_t POLL_COUNT = 40;

static const uint16_t REG_DEVICE_TYPE = 10;  // 6 registers, ASCII
static const uint16_t REG_GRID_PRESENT = 45;  // found by testing: 1 = grid plugged in
static const uint16_t REG_CHARGE_STATE = 53;  // found by testing: 1 = charging, 2 = full / not charging
static const uint16_t REG_SERIAL = 17;       // 4 registers, low word first (warhammerkid add_sn_field)
static const uint16_t REG_ARM_VERSION = 23;  // 2 registers
static const uint16_t REG_DSP_VERSION = 25;  // 2 registers
static const uint16_t REG_DC_INPUT_POWER = 36;
static const uint16_t REG_AC_INPUT_POWER = 37;
static const uint16_t REG_AC_OUTPUT_POWER = 38;
static const uint16_t REG_DC_OUTPUT_POWER = 39;
static const uint16_t REG_BATTERY_PERCENT = 43;
static const uint16_t REG_AC_OUTPUT_ON = 48;
static const uint16_t REG_DC_OUTPUT_ON = 49;
static const uint16_t REG_AC_INPUT_VOLTAGE = 77;
static const uint16_t REG_DC_INPUT_VOLTAGE = 86;
static const uint16_t REG_PACK_VOLTAGE = 98;  // 0.01 V, unverified on EB3A

// EB3A spec sheet: 268.8 Wh, 12 Ah -> 22.4 V nominal LiFePO4 pack.
static const float PACK_NOMINAL_V = 22.4f;

static const uint16_t REG_AC_OUTPUT_CTRL = 3007;
static const uint16_t REG_DC_OUTPUT_CTRL = 3008;
static const uint16_t REG_LED_MODE = 3034;
static const uint16_t REG_POWER_OFF = 3060;  // write 1: switches the whole EB3A off
static const uint16_t REG_ECO_ON = 3063;
static const uint16_t REG_ECO_SHUTDOWN = 3064;
static const uint16_t REG_CHARGING_MODE = 3065;
static const uint16_t REG_POWER_LIFTING = 3066;

// LedMode: LOW=1 HIGH=2 SOS=3 OFF=4.  ChargingMode: STANDARD=0 SILENT=1 TURBO=2.
static const uint16_t LED_INVALID = 0xFFFF;

struct State {
  bool valid = false;         // main block (10..49) parsed
  bool validDetails = false;  // 70..90 parsed
  bool validControls = false; // 3034 and 3060..3066 parsed
  char deviceType[13] = {0};
  uint64_t serialNumber = 0;
  uint32_t armVersionRaw = 0;  // /100
  uint32_t dspVersionRaw = 0;
  uint16_t dcInputW = 0;
  uint16_t acInputW = 0;
  uint16_t acOutputW = 0;
  uint16_t dcOutputW = 0;
  uint16_t batteryPercent = 0;
  bool acOutputOn = false;
  bool dcOutputOn = false;
  int8_t gridPresent = -1;         // reg 45: 1/0, -1 = not read
  uint16_t chargeState = 0xFFFF;   // reg 53: 1 charging, 2 full / not charging, 0xFFFF = not read
  uint16_t acInputVoltageRaw = 0;
  uint16_t dcInputVoltageRaw = 0;
  uint16_t packVoltageRaw = 0;  // reg 98, 0.01 V
  bool validPack = false;
  uint16_t ledMode = LED_INVALID;
  uint16_t chargingMode = 0xFFFF;
  bool ecoOn = false;
  uint16_t ecoShutdown = 0;
  bool powerLiftingOn = false;
};

// Parse the data bytes of a 0x03 response (big-endian registers) whose first
// register is startReg. Fields fully inside the payload are updated.
// Returns true if at least one known register was found.
bool parse(uint16_t startReg, const uint8_t* data, size_t dataLen, State& s);

// AC input volts. Raw >= 1000 is taken as 0.1 V units, otherwise whole volts.
float acInputVolts(uint16_t raw);
// DC input volts (0.01 V units).
float dcInputVolts(uint16_t raw);
// Battery pack volts from reg 98 if it is plausible for the 22.4 V pack (18..30 V), else 0.
float packVolts(const State& s);
// Amps = watts / volts, 0 when the voltage is too low to be meaningful.
float amps(uint16_t watts, float volts, float minVolts);
// "1234.56" style version string from the raw /100 value. buf >= 16 bytes.
void versionString(uint32_t raw, char* buf, size_t len);

// Enum <-> Tuya enum name. Unknown -> nullptr / -1.
const char* ledModeName(uint16_t v);
int ledModeFromName(const char* name);
const char* chargingModeName(uint16_t v);
int chargingModeFromName(const char* name);
// Eco shutdown timer (reg 3064): 1..4 hours <-> "1h".."4h"
const char* ecoShutdownName(uint16_t v);
int ecoShutdownFromName(const char* name);

// Grid power present on the AC input (EB3A switches to battery automatically, UPS-style).
bool gridConnected(const State& s);
// "charging", "full", "grid" (plugged in, not charging, below full) or "battery"
const char* chargeStatus(const State& s);

}  // namespace eb3a
