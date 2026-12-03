// Schedules for AC, DC + USB and the light, run by the bridge itself (they work with the app closed).
// Pure C++ (no Arduino deps) so parsing and the trigger logic can be unit-tested on a PC.
//
// Text form (stored in NVS, sent to the app as DP 133 "schedules", used by /api/schedules):
//   entries separated by ';', each "group,when,days,action,enabled,guard,last"
//   group  : ac | dc | light
//   when   : HHMM       at that local time (24 h)
//            B<NN / B>NN when the battery falls to NN % or below / rises to NN % or above
//            G0 / G1     when grid power is lost / comes back
//            S0 / S1     when solar input stops / starts (10 W or more counts as solar)
//            T<epoch>    countdown: once, at that time (UTC seconds); removed after it ran
//   days   : bit mask, bit 0 = Monday ... bit 6 = Sunday (127 = every day); ignored for T
//            0 = once: runs at its next chance (any day), then the bridge switches it off (enabled 0)
//   action : on | off (ac, dc); off | low | high | sos (light)
//   enabled: 1 | 0
//   guard  : 0, or a battery % below which an "on" action is skipped (protects the battery)
//   last   : "" or "<epoch>:<ok|low|miss>" - when it last ran and how (written by the bridge)
// The older 5-field form (no guard / last) is still accepted.
// Example: "ac,0700,31,on,1,20,1795500000:ok;ac,B<20,127,off,1,0,;light,G0,127,low,1,0,"
#pragma once
#include <stdint.h>
#include <string>

namespace schedule {

static const int MAX_PER_GROUP = 8;
static const int MAX_TOTAL = 24;

enum Group : uint8_t { AC = 0, DC = 1, LIGHT = 2 };
enum Kind : uint8_t { TIME = 0, BAT_BELOW, BAT_ABOVE, GRID_LOST, GRID_BACK, TIMER, SOLAR_LOST, SOLAR_BACK };
enum Result : uint8_t { NONE = 0, OK, LOW_BATTERY, MISSED };

struct Entry {
  uint8_t group = 0;
  uint8_t kind = TIME;
  uint8_t hour = 0, minute = 0;  // TIME
  uint8_t level = 0;             // BAT_BELOW / BAT_ABOVE, %
  uint32_t at = 0;               // TIMER, UTC seconds
  uint8_t days = 127;            // bit 0 = Monday
  uint8_t action = 0;            // ac/dc: 0 off, 1 on; light: 0 off, 1 low, 2 high, 3 sos
  bool enabled = true;
  uint8_t guard = 0;             // min battery % for "on" actions, 0 = no guard
  uint32_t lastAt = 0;           // last run, UTC seconds
  uint8_t lastResult = NONE;
  bool armed = true;             // battery triggers: fires once per crossing (not stored)
};

struct List {
  Entry e[MAX_TOTAL];
  int n = 0;
};

const char* groupName(uint8_t g);              // "ac", "dc", "light"
const char* actionName(uint8_t g, uint8_t a);  // "on", "off", "low", ...
const char* resultName(uint8_t r);             // "", "ok", "low", "miss"
bool switchesOn(const Entry& e);               // action turns something on (guard applies)

// Parses text into out. Returns false (out unchanged) if anything is malformed or over the limits.
bool parse(const std::string& text, List& out);
std::string format(const List& l);

// What the bridge knows right now, for deciding which entries fire.
struct Now {
  uint32_t epoch;    // UTC seconds
  int weekday;       // 0 = Monday ... 6 = Sunday (local)
  int hour, minute;  // local
  int soc;           // battery %, -1 = unknown
  int grid;          // 1 plugged in, 0 not, -1 unknown
  int lastGrid;      // grid at the previous call (-1 = unknown)
  int solar;         // 1 solar input >= 10 W, 0 not, -1 unknown
  int lastSolar;     // solar at the previous call (-1 = unknown)
  bool newMinute;    // first call in this local minute (TIME entries fire only then)
};

// Calls fire(index) for every enabled entry that is due now, and updates battery-trigger arming
// (re-armed 3 % past the level). Call often (every loop pass is fine).
template <typename F>
void tick(List& l, const Now& t, F fire) {
  for (int i = 0; i < l.n; i++) {
    Entry& x = l.e[i];
    if (!x.enabled) continue;
    bool today = !x.days || (x.days >> t.weekday & 1);  // days 0 = once, any day
    switch (x.kind) {
      case TIME:
        if (t.newMinute && today && x.hour == t.hour && x.minute == t.minute) fire(i);
        break;
      case BAT_BELOW:
        if (t.soc < 0) break;
        if (x.armed && t.soc <= x.level) {
          x.armed = false;
          if (today) fire(i);
        } else if (!x.armed && t.soc >= x.level + 3) {
          x.armed = true;
        }
        break;
      case BAT_ABOVE:
        if (t.soc < 0) break;
        if (x.armed && t.soc >= x.level) {
          x.armed = false;
          if (today) fire(i);
        } else if (!x.armed && t.soc <= x.level - 3) {
          x.armed = true;
        }
        break;
      case GRID_LOST:
        if (today && t.lastGrid == 1 && t.grid == 0) fire(i);
        break;
      case GRID_BACK:
        if (today && t.lastGrid == 0 && t.grid == 1) fire(i);
        break;
      case SOLAR_LOST:
        if (today && t.lastSolar == 1 && t.solar == 0) fire(i);
        break;
      case SOLAR_BACK:
        if (today && t.lastSolar == 0 && t.solar == 1) fire(i);
        break;
      case TIMER:
        if (x.at && t.epoch >= x.at) fire(i);
        break;
    }
  }
}

// Battery triggers start disarmed if the battery is already past the level (no firing at boot).
void armFor(List& l, int soc);

}  // namespace schedule
