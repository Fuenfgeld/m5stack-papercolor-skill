#include "wav_dump.h"

#include <Arduino.h>

#include <cstring>

namespace wav_dump {
namespace {

constexpr char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void put16(uint8_t* p, uint16_t v) {
  p[0] = v & 0xFF;
  p[1] = v >> 8;
}
void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = (v >> (8 * i)) & 0xFF;
}

void buildHeader(uint8_t* h, uint32_t dataBytes, uint32_t rate) {
  memcpy(h, "RIFF", 4);
  put32(h + 4, 36 + dataBytes);
  memcpy(h + 8, "WAVEfmt ", 8);
  put32(h + 16, 16);         // fmt chunk size
  put16(h + 20, 1);          // PCM
  put16(h + 22, 1);          // mono
  put32(h + 24, rate);
  put32(h + 28, rate * 2);   // byte rate
  put16(h + 32, 2);          // block align
  put16(h + 34, 16);         // bits per sample
  memcpy(h + 36, "data", 4);
  put32(h + 40, dataBytes);
}

// The WAV file is the 44-byte header followed by the little-endian samples (the ESP32 is
// little-endian, so the sample array bytes can be used as they are).
struct WavView {
  uint8_t header[kHeaderBytes];
  const uint8_t* pcm;
  size_t total;
  uint8_t at(size_t i) const { return i < kHeaderBytes ? header[i] : pcm[i - kHeaderBytes]; }
};

uint32_t crc32(const WavView& w) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < w.total; ++i) {
    crc ^= w.at(i);
    for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

size_t encodeLine(const WavView& w, size_t offset, char* out) {
  const size_t end = offset + kBytesPerLine < w.total ? offset + kBytesPerLine : w.total;
  size_t o = 0;
  for (size_t i = offset; i < end; i += 3) {
    const size_t left = end - i;
    const uint32_t v = (w.at(i) << 16) | ((left > 1 ? w.at(i + 1) : 0) << 8) | (left > 2 ? w.at(i + 2) : 0);
    out[o++] = kB64[(v >> 18) & 63];
    out[o++] = kB64[(v >> 12) & 63];
    out[o++] = left > 1 ? kB64[(v >> 6) & 63] : '=';
    out[o++] = left > 2 ? kB64[v & 63] : '=';
  }
  out[o] = '\0';
  return o;
}

}  // namespace

void send(const int16_t* samples, size_t n, uint32_t rate, size_t first, size_t count) {
  WavView w;
  const uint32_t dataBytes = static_cast<uint32_t>(n * sizeof(int16_t));
  buildHeader(w.header, dataBytes, rate);
  w.pcm = reinterpret_cast<const uint8_t*>(samples);
  w.total = kHeaderBytes + dataBytes;
  const size_t lines = (w.total + kBytesPerLine - 1) / kBytesPerLine;
  const size_t last = (count == 0 || first + count > lines) ? lines : first + count;

  Serial.setTxTimeoutMs(250);  // block (not drop) while the host is slow, within reason
  Serial.printf("=====WAV-BEGIN bytes=%u rate=%lu lines=%u crc32=%08lx=====\n", (unsigned)w.total,
                (unsigned long)rate, (unsigned)lines, (unsigned long)crc32(w));
  char b64[80];
  size_t sent = 0;
  for (size_t line = first; line < last; ++line, ++sent) {
    encodeLine(w, line * kBytesPerLine, b64);
    Serial.printf("WAV %u %s\n", (unsigned)line, b64);
    if ((line & 31) == 31) delay(1);  // let the USB stack drain
  }
  Serial.printf("=====WAV-END lines_sent=%u=====\n", (unsigned)sent);
  Serial.flush();
}

}  // namespace wav_dump
