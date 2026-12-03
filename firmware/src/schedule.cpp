#include "schedule.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace schedule {

static const char* const GROUPS[] = {"ac", "dc", "light"};
static const char* const ONOFF[] = {"off", "on"};
static const char* const LIGHTS[] = {"off", "low", "high", "sos"};
static const char* const RESULTS[] = {"", "ok", "low", "miss"};

const char* groupName(uint8_t g) { return g < 3 ? GROUPS[g] : "?"; }

const char* actionName(uint8_t g, uint8_t a) {
  if (g == LIGHT) return a < 4 ? LIGHTS[a] : "?";
  return a < 2 ? ONOFF[a] : "?";
}

const char* resultName(uint8_t r) { return r < 4 ? RESULTS[r] : ""; }

bool switchesOn(const Entry& e) { return e.action != 0; }  // "off" is 0 for every group

static int find(const char* const* names, int n, const std::string& s) {
  for (int i = 0; i < n; i++)
    if (s == names[i]) return i;
  return -1;
}

static bool digits(const std::string& s) { return !s.empty() && strspn(s.c_str(), "0123456789") == s.size(); }

static bool parseWhen(const std::string& w, Entry& x) {
  if (w.size() == 4 && digits(w)) {
    int hhmm = atoi(w.c_str());
    if (hhmm / 100 > 23 || hhmm % 100 > 59) return false;
    x.kind = TIME;
    x.hour = (uint8_t)(hhmm / 100);
    x.minute = (uint8_t)(hhmm % 100);
    return true;
  }
  if (w.size() >= 3 && w[0] == 'B' && (w[1] == '<' || w[1] == '>') && digits(w.substr(2))) {
    int lvl = atoi(w.c_str() + 2);
    if (lvl < 1 || lvl > 100) return false;
    x.kind = w[1] == '<' ? BAT_BELOW : BAT_ABOVE;
    x.level = (uint8_t)lvl;
    return true;
  }
  if (w == "G0" || w == "G1") {
    x.kind = w == "G0" ? GRID_LOST : GRID_BACK;
    return true;
  }
  if (w == "S0" || w == "S1") {
    x.kind = w == "S0" ? SOLAR_LOST : SOLAR_BACK;
    return true;
  }
  if (w.size() >= 2 && w[0] == 'T' && digits(w.substr(1))) {
    x.kind = TIMER;
    x.at = (uint32_t)strtoul(w.c_str() + 1, nullptr, 10);
    return x.at > 0;
  }
  return false;
}

static bool parseEntry(const std::string& item, Entry& x) {
  std::string f[7];
  int k = 0;
  size_t start = 0;
  for (size_t i = 0; i <= item.size(); i++) {
    if (i == item.size() || item[i] == ',') {
      if (k >= 7) return false;
      f[k++] = item.substr(start, i - start);
      start = i + 1;
    }
  }
  if (k != 5 && k != 7) return false;
  int g = find(GROUPS, 3, f[0]);
  if (g < 0) return false;
  x.group = (uint8_t)g;
  if (!parseWhen(f[1], x)) return false;
  if (!digits(f[2])) return false;
  int days = atoi(f[2].c_str());
  if (days > 127 || days < 0) return false;  // 0 = once
  x.days = (uint8_t)(x.kind == TIMER ? 127 : days);
  int a = g == LIGHT ? find(LIGHTS, 4, f[3]) : find(ONOFF, 2, f[3]);
  if (a < 0) return false;
  x.action = (uint8_t)a;
  if (f[4] != "0" && f[4] != "1") return false;
  x.enabled = f[4] == "1";
  if (k == 7) {
    if (!f[5].empty()) {
      if (!digits(f[5]) || atoi(f[5].c_str()) > 100) return false;
      x.guard = (uint8_t)atoi(f[5].c_str());
    }
    size_t colon = f[6].find(':');
    if (colon != std::string::npos) {  // results are informational: ignore anything odd
      x.lastAt = (uint32_t)strtoul(f[6].c_str(), nullptr, 10);
      int r = find(RESULTS, 4, f[6].substr(colon + 1));
      x.lastResult = (uint8_t)(r > 0 ? r : NONE);
      if (!x.lastResult) x.lastAt = 0;
    }
  }
  return true;
}

bool parse(const std::string& text, List& out) {
  List l;
  int perGroup[3] = {0, 0, 0};
  size_t start = 0;
  for (size_t i = 0; i <= text.size(); i++) {
    if (i < text.size() && text[i] != ';') continue;
    std::string item = text.substr(start, i - start);
    start = i + 1;
    if (item.empty()) continue;
    if (l.n >= MAX_TOTAL) return false;
    Entry x;
    if (!parseEntry(item, x)) return false;
    if (++perGroup[x.group] > MAX_PER_GROUP) return false;
    l.e[l.n++] = x;
  }
  out = l;
  return true;
}

std::string format(const List& l) {
  std::string s;
  char when[16], last[24], buf[80];
  for (int i = 0; i < l.n; i++) {
    const Entry& x = l.e[i];
    switch (x.kind) {
      case TIME: snprintf(when, sizeof(when), "%02u%02u", x.hour, x.minute); break;
      case BAT_BELOW: snprintf(when, sizeof(when), "B<%u", x.level); break;
      case BAT_ABOVE: snprintf(when, sizeof(when), "B>%u", x.level); break;
      case GRID_LOST: snprintf(when, sizeof(when), "G0"); break;
      case GRID_BACK: snprintf(when, sizeof(when), "G1"); break;
      case SOLAR_LOST: snprintf(when, sizeof(when), "S0"); break;
      case SOLAR_BACK: snprintf(when, sizeof(when), "S1"); break;
      default: snprintf(when, sizeof(when), "T%lu", (unsigned long)x.at); break;
    }
    if (x.lastResult) snprintf(last, sizeof(last), "%lu:%s", (unsigned long)x.lastAt, resultName(x.lastResult));
    else last[0] = 0;
    snprintf(buf, sizeof(buf), "%s%s,%s,%u,%s,%d,%u,%s", i ? ";" : "", groupName(x.group), when, x.days,
             actionName(x.group, x.action), x.enabled ? 1 : 0, x.guard, last);
    s += buf;
  }
  return s;
}

void armFor(List& l, int soc) {
  for (int i = 0; i < l.n; i++) {
    Entry& x = l.e[i];
    if (soc < 0) x.armed = true;
    else if (x.kind == BAT_BELOW) x.armed = soc > x.level;
    else if (x.kind == BAT_ABOVE) x.armed = soc < x.level;
  }
}

}  // namespace schedule
