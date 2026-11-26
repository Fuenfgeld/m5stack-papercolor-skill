#include "sht40.h"

#include <M5Unified.h>

namespace sht40 {
namespace {

constexpr uint32_t kFreq = 400000;
constexpr uint8_t kCmdMeasureHigh = 0xFD;
constexpr uint8_t kCmdSerial = 0x89;
constexpr uint32_t kMeasureWaitMs = 10;  // datasheet max 8.3 ms
constexpr uint32_t kSerialWaitMs = 2;

// CRC-8, polynomial 0x31, init 0xFF (datasheet section 4.4).
uint8_t crc8(const uint8_t* data, int len) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b) crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x31) : static_cast<uint8_t>(crc << 1);
  }
  return crc;
}

// Sends a one-byte command, waits, reads two CRC-protected words.
bool command(uint8_t cmd, uint32_t waitMs, uint16_t* w0, uint16_t* w1) {
  auto& bus = M5.In_I2C;
  bool ok = bus.start(kAddress, false, kFreq) && bus.write(cmd);
  bus.stop();
  if (!ok) return false;
  delay(waitMs);
  uint8_t rx[6];
  ok = bus.start(kAddress, true, kFreq) && bus.read(rx, sizeof(rx), true);
  bus.stop();
  if (!ok || crc8(rx, 2) != rx[2] || crc8(rx + 3, 2) != rx[5]) return false;
  *w0 = static_cast<uint16_t>((rx[0] << 8) | rx[1]);
  *w1 = static_cast<uint16_t>((rx[3] << 8) | rx[4]);
  return true;
}

}  // namespace

bool begin(uint32_t* serial) {
  uint16_t hi = 0, lo = 0;
  if (!command(kCmdSerial, kSerialWaitMs, &hi, &lo)) return false;
  *serial = (static_cast<uint32_t>(hi) << 16) | lo;
  return true;
}

bool read(Reading* out) {
  uint16_t rawT = 0, rawH = 0;
  if (!command(kCmdMeasureHigh, kMeasureWaitMs, &rawT, &rawH)) return false;
  out->temperatureC = -45.0f + 175.0f * rawT / 65535.0f;
  const float rh = -6.0f + 125.0f * rawH / 65535.0f;
  out->humidityPct = rh < 0 ? 0 : (rh > 100 ? 100 : rh);
  return true;
}

}  // namespace sht40
