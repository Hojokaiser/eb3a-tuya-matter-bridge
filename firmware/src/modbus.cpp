#include "modbus.h"

namespace modbus {

uint16_t crc16(const uint8_t* data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

static size_t finish(uint8_t* out, size_t n) {
  uint16_t c = crc16(out, n);
  out[n] = c & 0xFF;  // little-endian on the wire
  out[n + 1] = c >> 8;
  return n + 2;
}

static size_t build(uint8_t* out, uint8_t fn, uint16_t a, uint16_t b) {
  out[0] = DEVICE_ADDR;
  out[1] = fn;
  out[2] = a >> 8;
  out[3] = a & 0xFF;
  out[4] = b >> 8;
  out[5] = b & 0xFF;
  return finish(out, 6);
}

size_t buildRead(uint8_t* out, uint16_t startReg, uint16_t count) {
  return build(out, 0x03, startReg, count);
}

size_t buildWrite(uint8_t* out, uint16_t reg, uint16_t value) {
  return build(out, 0x06, reg, value);
}

int frameStatus(const uint8_t* buf, size_t len) {
  if (len < 1) return 0;
  if (buf[0] != DEVICE_ADDR) return -1;
  if (len < 2) return 0;

  size_t total;
  uint8_t fn = buf[1];
  if (fn == 0x03) {
    if (len < 3) return 0;
    total = 3 + (size_t)buf[2] + 2;
  } else if (fn == 0x06) {
    total = 8;
  } else if (fn == 0x83 || fn == 0x86) {  // exception response
    total = 5;
  } else {
    return -1;
  }
  if (len < total) return 0;

  uint16_t want = crc16(buf, total - 2);
  uint16_t got = buf[total - 2] | (uint16_t(buf[total - 1]) << 8);
  return want == got ? (int)total : -1;
}

}  // namespace modbus
