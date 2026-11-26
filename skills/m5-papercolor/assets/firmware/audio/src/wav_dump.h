// Serial dump of a recording as a 16-bit mono WAV file, framed for a host script
// (host_audio.py). USB CDC on this board drops and delays lines, so every payload line
// carries its index and the host can ask for missing ranges again:
//
//   =====WAV-BEGIN bytes=<n> rate=<hz> lines=<L> crc32=<8 hex>=====
//   WAV <index> <base64 of bytes [index*57, index*57+57)>
//   ...
//   =====WAV-END lines_sent=<k>=====
//
// "dump" sends every line; "dump <first> <count>" re-sends a range (same framing).
// crc32 is the standard CRC-32 (zlib.crc32) of the whole WAV file.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wav_dump {

constexpr size_t kBytesPerLine = 57;  // -> 76 base64 characters
constexpr size_t kHeaderBytes = 44;

// Sends lines [first, first+count) of the WAV built from samples (count 0 = to the end).
void send(const int16_t* samples, size_t n, uint32_t rate, size_t first, size_t count);

}  // namespace wav_dump
