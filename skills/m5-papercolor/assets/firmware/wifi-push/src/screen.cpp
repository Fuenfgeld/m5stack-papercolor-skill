#include "screen.h"

#include <M5Unified.h>

#include "diag.h"
#include "pc6f.h"

namespace screen {
namespace {

constexpr uint32_t kRefreshTimeoutMs = 60000;
constexpr uint32_t kBlack = 0x000000, kWhite = 0xFFFFFF, kBlue = 0x6440FF;

State gState;
bool gPendingIsImage = false;
bool gRefreshingIsImage = false;
uint32_t gRefreshStartMs = 0;

void queue(bool isImage, uint32_t seq) {
  if (gState.pending && gPendingIsImage) {
    ++gState.superseded;
    diag::logf("event=superseded seq=%lu by_seq=%lu", (unsigned long)gState.pendingSeq, (unsigned long)seq);
  }
  gState.pending = true;
  gState.pendingSeq = seq;
  gPendingIsImage = isImage;
}

void startRefresh() {
  gRefreshStartMs = millis();
  M5.Display.display();  // transfer + start refresh; returns once BUSY went low
  gState.lastTransferMs = millis() - gRefreshStartMs;
  gState.refreshing = true;
  gState.pending = false;
  gState.refreshingSeq = gState.pendingSeq;
  gRefreshingIsImage = gPendingIsImage;
  diag::logf("event=refresh_start seq=%lu image=%d transfer_ms=%lu busy=%d", (unsigned long)gState.refreshingSeq,
             gRefreshingIsImage, (unsigned long)gState.lastTransferMs, M5.Display.displayBusy());
}

void finishRefresh(bool timedOut) {
  gState.refreshing = false;
  gState.lastRefreshMs = millis() - gRefreshStartMs;
  if (timedOut) diag::setLastError("refresh seq=%lu still busy after %lu ms", (unsigned long)gState.refreshingSeq,
                                   (unsigned long)gState.lastRefreshMs);
  if (gRefreshingIsImage) {
    ++gState.imagesShown;
    gState.shownSeq = gState.refreshingSeq;
  }
  diag::logf("event=refresh_done seq=%lu refresh_ms=%lu images_shown=%lu", (unsigned long)gState.refreshingSeq,
             (unsigned long)gState.lastRefreshMs, (unsigned long)gState.imagesShown);
}

}  // namespace

void begin() {
  auto& d = M5.Display;
  d.setAutoDisplay(false);                 // otherwise every draw call starts a ~15 s refresh
  d.setEpdMode(epd_mode_t::epd_fastest);   // nearest colour, no dithering (host already dithers)
  d.setRotation(0);                        // 400x600 portrait = PC6F orientation
}

void drawImage(const uint8_t* file, uint32_t seq) {
  static lgfx::rgb888_t line[pc6f::kWidth];
  static lgfx::rgb888_t readback[pc6f::kWidth];
  uint32_t mismatch = 0;
  const uint32_t t0 = millis();
  auto& d = M5.Display;
  d.setRotation(0);
  d.startWrite();
  const uint8_t* row = file + pc6f::kHeaderSize;
  for (int y = 0; y < pc6f::kHeight; ++y, row += pc6f::kRowBytes) {
    for (int x = 0; x < pc6f::kWidth; x += 2) {
      uint32_t left = kWhite, right = kWhite;  // validate() guarantees both codes are valid
      pc6f::codeToRgb(row[x / 2] >> 4, &left);
      pc6f::codeToRgb(row[x / 2] & 0x0F, &right);
      line[x] = left;
      line[x + 1] = right;
    }
    d.pushImage(0, y, pc6f::kWidth, 1, line);
    d.readRect(0, y, pc6f::kWidth, 1, readback);
    for (int x = 0; x < pc6f::kWidth; ++x) {
      if (readback[x].r != line[x].r || readback[x].g != line[x].g || readback[x].b != line[x].b) ++mismatch;
    }
  }
  d.endWrite();
  gState.lastDecodeMs = millis() - t0;
  gState.lastDecodeMismatch = mismatch;
  diag::logf("event=decoded seq=%lu decode_ms=%lu mismatch_px=%lu epd_mode=%d", (unsigned long)seq,
             (unsigned long)gState.lastDecodeMs, (unsigned long)mismatch, (int)d.getEpdMode());
  queue(true, seq);
}

void drawStatus(const char* const* lines, int count) {
  auto& d = M5.Display;
  d.setRotation(0);
  d.startWrite();
  d.fillScreen(kWhite);
  d.fillRect(0, 0, d.width(), 56, kBlue);
  d.setTextDatum(middle_left);
  d.setFont(&fonts::FreeSansBold12pt7b);
  d.setTextColor(kWhite, kBlue);
  d.drawString("PaperColor Wi-Fi push", 16, 28);
  d.setFont(&fonts::FreeSans12pt7b);
  d.setTextColor(kBlack, kWhite);
  d.setTextDatum(top_left);
  for (int i = 0; i < count; ++i) d.drawString(lines[i], 16, 80 + i * 36);
  d.endWrite();
  queue(false, 0);
}

void poll() {
  if (gState.refreshing) {
    const bool busy = M5.Display.displayBusy();
    const bool timedOut = millis() - gRefreshStartMs > kRefreshTimeoutMs;
    if (!busy || timedOut) finishRefresh(busy && timedOut);
    return;
  }
  if (gState.pending && !M5.Display.displayBusy()) startRefresh();
}

const State& state() { return gState; }

}  // namespace screen
