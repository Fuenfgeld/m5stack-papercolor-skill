// PC6F framebuffer format (host side: assets/host/src/papercolor/rawformat.py).
//
// offset size field (little-endian)
// 0      4    magic "PC6F"
// 4      1    version (1)
// 5      1    bits per pixel (4)
// 6      2    width  (must be 400)
// 8      2    height (must be 600)
// 10     2    reserved, must be 0
// 12     ...  rows top-first, 200 bytes per row, high nibble = left pixel
//
// Nibble values are native panel codes: 0 black, 1 white, 2 yellow, 3 red, 5 blue, 6 green.
#pragma once

#include <cstddef>
#include <cstdint>

namespace pc6f {

constexpr uint8_t kVersion = 1;
constexpr uint8_t kBitsPerPixel = 4;
constexpr uint16_t kWidth = 400;
constexpr uint16_t kHeight = 600;
constexpr size_t kHeaderSize = 12;
constexpr size_t kRowBytes = (kWidth + 1) / 2;
constexpr size_t kFileSize = kHeaderSize + kRowBytes * kHeight;  // 120012
static_assert(kWidth % 2 == 0, "decoder assumes no padding nibble");

// Exact RGB values of M5GFX epd_palette[] (Panel_ED2208.inl), so the driver's
// nearest-colour mapping is an identity. Returns false for unused codes.
bool codeToRgb(uint8_t code, uint32_t* rgb);

// Checks header, length and every nibble. Returns 0 when valid, otherwise the
// HTTP status to answer with (400 or 413) and a short reason in `reason`.
int validate(const uint8_t* data, size_t len, char* reason, size_t reasonLen);

}  // namespace pc6f
