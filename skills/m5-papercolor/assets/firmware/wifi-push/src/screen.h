// Panel ownership: framebuffer writes and a non-blocking refresh state machine.
//
// Busy behaviour ("latest wins"): the ED2208 driver reads the framebuffer only
// inside display() (transfer), never during the ~15 s panel refresh. So a new
// image is decoded into the framebuffer immediately, even while a refresh runs,
// and marked pending. poll() starts one refresh for whatever is pending once the
// panel is idle. Images that were pending and got overwritten are "superseded"
// and never shown. Clients never need to retry on busy.
#pragma once

#include <cstdint>

namespace screen {

struct State {
  bool refreshing = false;
  bool pending = false;
  uint32_t pendingSeq = 0;      // image seq waiting for a refresh (0 = status screen / none)
  uint32_t refreshingSeq = 0;   // image seq being refreshed now (0 = status screen)
  uint32_t shownSeq = 0;        // last image seq whose refresh completed
  uint32_t imagesShown = 0;     // completed image refreshes (status screens excluded)
  uint32_t superseded = 0;      // images overwritten before being shown
  uint32_t lastRefreshMs = 0;   // display() call until BUSY released
  uint32_t lastTransferMs = 0;  // time spent inside display()
  uint32_t lastDecodeMs = 0;    // PC6F -> framebuffer, including the readback check
  // Pixels whose framebuffer readback differs from the exact palette RGB written
  // (0 = the driver's nearest-colour step maps every pixel to its own code).
  uint32_t lastDecodeMismatch = 0;
};

void begin();

// Decodes a validated PC6F file into the framebuffer and queues a refresh.
void drawImage(const uint8_t* file, uint32_t seq);

// Draws the boot / connectivity screen and queues a refresh.
void drawStatus(const char* const* lines, int count);

// Starts pending refreshes and detects completion. Call from loop().
void poll();

const State& state();

}  // namespace screen
