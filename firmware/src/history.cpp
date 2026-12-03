#include "history.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <algorithm>

namespace history {

static bool mounted = false;

bool begin() {
  mounted = LittleFS.begin(true);  // format the data partition on first use
  if (!mounted) return false;
  if (!LittleFS.exists("/h")) LittleFS.mkdir("/h");
  return true;
}

void dayPath(uint32_t day, char* buf, size_t len) { snprintf(buf, len, "/h/%08lu.bin", (unsigned long)day); }

void usage(size_t& used, size_t& total) {
  used = mounted ? LittleFS.usedBytes() : 0;
  total = mounted ? LittleFS.totalBytes() : 0;
}

size_t listDays(uint32_t* out, size_t max) {
  if (!mounted) return 0;
  size_t n = 0;
  File dir = LittleFS.open("/h");
  if (!dir) return 0;
  for (File f = dir.openNextFile(); f && n < max; f = dir.openNextFile()) {
    const char* name = f.name();  // "YYYYMMDD.bin" (no directory on core 2.x)
    const char* slash = strrchr(name, '/');
    if (slash) name = slash + 1;
    uint32_t d = strtoul(name, nullptr, 10);
    if (d >= 20200101 && d <= 21000101) out[n++] = d;
  }
  std::sort(out, out + n, [](uint32_t a, uint32_t b) { return a > b; });
  return n;
}

static void prune(uint32_t today) {
  uint32_t days[64];
  size_t n = listDays(days, 64);
  // Keep KEEP_DAYS files and at least 48 KB free; never delete today's file.
  for (size_t i = n; i-- > 0;) {
    size_t used, total;
    usage(used, total);
    bool tooMany = i >= (size_t)KEEP_DAYS;
    bool tooFull = total - used < 48 * 1024;
    if (!(tooMany || tooFull) || days[i] == today) break;
    char path[24];
    dayPath(days[i], path, sizeof(path));
    LittleFS.remove(path);
    Serial.printf("[HIST] removed %s\n", path);
  }
}

bool append(uint32_t day, const Record& r) {
  if (!mounted) return false;
  char path[24];
  dayPath(day, path, sizeof(path));
  bool newDay = !LittleFS.exists(path);
  if (newDay) prune(day);
  File f = LittleFS.open(path, FILE_APPEND);
  if (!f) return false;
  size_t w = f.write((const uint8_t*)&r, sizeof(r));
  f.close();
  return w == sizeof(r);
}

}  // namespace history
