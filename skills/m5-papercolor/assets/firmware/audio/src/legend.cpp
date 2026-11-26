#include "legend.h"

#include <M5Unified.h>

#include "kvlog.h"

namespace legend {
namespace {

constexpr uint32_t kBlack = 0x000000, kWhite = 0xFFFFFF, kBlue = 0x6440FF, kRed = 0xBF0000;
bool gRefreshing = false;
uint32_t gStartMs = 0;

}  // namespace

void begin() {
  M5.Display.setAutoDisplay(false);
  M5.Display.setEpdMode(epd_mode_t::epd_fastest);
  M5.Display.setRotation(0);
}

void startRefresh() {
  if (gRefreshing) return;
  auto& d = M5.Display;
  d.startWrite();
  d.fillScreen(kWhite);
  d.fillRect(0, 0, d.width(), 56, kBlue);
  d.setTextDatum(middle_left);
  d.setFont(&fonts::FreeSansBold12pt7b);
  d.setTextColor(kWhite, kBlue);
  d.drawString("PaperColor audio test", 16, 28);
  d.setFont(&fonts::FreeSans12pt7b);
  d.setTextColor(kBlack, kWhite);
  d.setTextDatum(top_left);
  // Each sound starts ~0.4 s after the press (codec power-up wait, see audio.cpp).
  const char* lines[] = {"A: 880 Hz tone, 0.3 s",
                         "B: beep, then speak for 3 s;",
                         "    the recording plays back",
                         "C: chime (ding-dong)",
                         "",
                         "Sounds start ~0.4 s after a press.",
                         "Serial 115200: type help"};
  for (int i = 0; i < 7; ++i) d.drawString(lines[i], 16, 76 + i * 32);
  d.setTextColor(kRed, kWhite);
  d.drawString("Volume 48/255 (moderate)", 16, 310);
  d.endWrite();
  gStartMs = millis();
  d.display();
  gRefreshing = true;
  kvlog("refresh_start", "transfer_ms=%lu busy=%d", (unsigned long)(millis() - gStartMs), d.displayBusy());
}

bool refreshing() { return gRefreshing; }

void poll() {
  if (gRefreshing && !M5.Display.displayBusy()) {
    gRefreshing = false;
    kvlog("refresh_done", "refresh_ms=%lu", (unsigned long)(millis() - gStartMs));
  }
}

}  // namespace legend
