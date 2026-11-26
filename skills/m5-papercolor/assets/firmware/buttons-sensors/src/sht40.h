// Minimal Sensirion SHT40 driver on M5Unified's internal I2C bus (M5.In_I2C,
// SDA G3 / SCL G2, address 0x44). M5Unified has no SHT4x support.
#pragma once

#include <cstdint>

namespace sht40 {

constexpr uint8_t kAddress = 0x44;

struct Reading {
  float temperatureC;
  float humidityPct;
};

// Reads the 32-bit serial number; true when the sensor answers with valid CRCs.
bool begin(uint32_t* serial);

// High-repeatability single shot (command 0xFD, ~9 ms). False on I2C or CRC error.
bool read(Reading* out);

}  // namespace sht40
