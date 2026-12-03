// Modbus-RTU helpers for BLUETTI's plaintext BLE protocol.
// Pure C++ (no Arduino deps) so it can be unit-tested on a PC.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace modbus {

static const uint8_t DEVICE_ADDR = 0x01;

// CRC-16/MODBUS (poly 0xA001 reflected, init 0xFFFF). Sent little-endian.
uint16_t crc16(const uint8_t* data, size_t len);

// Read holding registers (0x03). Writes 8 bytes to out, returns 8.
size_t buildRead(uint8_t* out, uint16_t startReg, uint16_t count);

// Write single register (0x06). Writes 8 bytes to out, returns 8.
size_t buildWrite(uint8_t* out, uint16_t reg, uint16_t value);

// Inspect a receive buffer that starts at a frame boundary.
//  > 0 : a complete, CRC-valid frame of that many bytes is at buf[0]
//    0 : need more bytes (response split over several notifications)
//   -1 : not a Modbus frame / CRC error
int frameStatus(const uint8_t* buf, size_t len);

}  // namespace modbus
