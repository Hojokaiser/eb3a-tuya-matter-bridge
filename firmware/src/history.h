// One sample per minute, one file per local day: /h/YYYYMMDD.bin on LittleFS.
// 16-byte little-endian records -> ~23 KB/day, 30 days fit the 896 KB data partition.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace history {

#pragma pack(push, 1)
struct Record {
  uint16_t minute;    // minute of the local day, 0..1439
  uint8_t soc;        // battery %
  uint8_t flags;      // bit0 grid, bit1 AC out on, bit2 DC out on, bit3 Bluetooth ok
  uint16_t acInW;
  uint16_t dcInW;     // solar / car input
  uint16_t acOutW;
  uint16_t dcOutW;    // DC + USB
  uint16_t acInDeciV; // AC input volts x10
  uint16_t dcInCentiV;// DC input volts x100
};
#pragma pack(pop)
static_assert(sizeof(Record) == 16, "history record must stay 16 bytes");

static const uint8_t FLAG_GRID = 1, FLAG_AC_ON = 2, FLAG_DC_ON = 4, FLAG_BLE_OK = 8;
static const int KEEP_DAYS = 30;

// Mount LittleFS (formats on first use). Returns false if storage is unavailable.
bool begin();
// Append a record to the file of the given day (YYYYMMDD). Prunes old days.
bool append(uint32_t yyyymmdd, const Record& r);
// Newest-first list of stored days, as YYYYMMDD numbers. Returns count written.
size_t listDays(uint32_t* out, size_t max);
// "/h/YYYYMMDD.bin"
void dayPath(uint32_t yyyymmdd, char* buf, size_t len);
// Bytes used / total of the data partition.
void usage(size_t& used, size_t& total);

}  // namespace history
