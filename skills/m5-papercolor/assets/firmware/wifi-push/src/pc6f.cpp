#include "pc6f.h"

#include <cstdio>
#include <cstring>

namespace pc6f {
namespace {

constexpr uint32_t kInvalid = 0xFFFFFFFFu;
// Indexed by nibble code; codes 4 and 7..15 are unused by the panel.
constexpr uint32_t kCodeRgb[16] = {
    0x000000,  // 0 black
    0xFFFFFF,  // 1 white
    0xFFF338,  // 2 yellow
    0xBF0000,  // 3 red
    kInvalid,  // 4 unused
    0x6440FF,  // 5 blue
    0x438A1C,  // 6 green
    kInvalid, kInvalid, kInvalid, kInvalid, kInvalid, kInvalid, kInvalid, kInvalid, kInvalid,
};

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

int fail(int status, char* reason, size_t reasonLen, const char* msg) {
  snprintf(reason, reasonLen, "%s", msg);
  return status;
}

}  // namespace

bool codeToRgb(uint8_t code, uint32_t* rgb) {
  const uint32_t v = kCodeRgb[code & 0x0F];
  if (v == kInvalid) return false;
  *rgb = v;
  return true;
}

int validate(const uint8_t* data, size_t len, char* reason, size_t reasonLen) {
  if (len < kHeaderSize) return fail(400, reason, reasonLen, "body shorter than 12-byte PC6F header");
  if (memcmp(data, "PC6F", 4) != 0) return fail(400, reason, reasonLen, "bad magic, expected PC6F");
  if (data[4] != kVersion) {
    snprintf(reason, reasonLen, "unsupported version %u, expected %u", data[4], kVersion);
    return 400;
  }
  if (data[5] != kBitsPerPixel) {
    snprintf(reason, reasonLen, "unsupported bpp %u, expected %u", data[5], kBitsPerPixel);
    return 400;
  }
  const uint16_t w = le16(data + 6), h = le16(data + 8);
  if (w != kWidth || h != kHeight) {
    snprintf(reason, reasonLen, "dimensions %ux%u, expected %ux%u (portrait)", w, h, kWidth, kHeight);
    return 400;
  }
  if (le16(data + 10) != 0) return fail(400, reason, reasonLen, "reserved header field must be 0");
  if (len != kFileSize) {
    snprintf(reason, reasonLen, "length %u, expected %u", (unsigned)len, (unsigned)kFileSize);
    return len > kFileSize ? 413 : 400;
  }
  const uint8_t* px = data + kHeaderSize;
  for (size_t i = 0; i < kRowBytes * kHeight; ++i) {
    const uint8_t nibbles[2] = {static_cast<uint8_t>(px[i] >> 4), static_cast<uint8_t>(px[i] & 0x0F)};
    for (int n = 0; n < 2; ++n) {
      if (kCodeRgb[nibbles[n]] == kInvalid) {
        const unsigned x = (i % kRowBytes) * 2 + n, y = i / kRowBytes;
        snprintf(reason, reasonLen, "unused colour code %u at x=%u y=%u (valid: 0,1,2,3,5,6)", nibbles[n], x, y);
        return 400;
      }
    }
  }
  return 0;
}

}  // namespace pc6f
