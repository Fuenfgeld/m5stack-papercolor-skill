#include "dashboard.h"

#include <M5Unified.h>

#include "kvlog.h"

namespace dashboard {
namespace {

constexpr uint32_t kBlack = 0x000000, kWhite = 0xFFFFFF, kRed = 0xBF0000, kBlue = 0x6440FF, kGreen = 0x438A1C;
constexpr uint32_t kRefreshTimeoutMs = 60000;

bool gRequested = false;
const char* gReason = "";
bool gRefreshing = false;
uint32_t gStartMs = 0;
uint32_t gDrawCount = 0;

void row(int y, const char* label, const char* value, uint32_t colour, const lgfx::IFont* font) {
  auto& d = M5.Display;
  d.setFont(&fonts::FreeSans12pt7b);
  d.setTextColor(kBlack, kWhite);
  d.drawString(label, 24, y + 8);
  d.setFont(font);
  d.setTextColor(colour, kWhite);
  d.drawString(value, 200, y);
  const int right = 200 + d.textWidth(value);
  if (right > d.width()) kvlog("screen_overflow", "row=\"%s\" right_px=%d width=%d", label, right, d.width());
}

void draw(const Values& v) {
  auto& d = M5.Display;
  d.setRotation(1);  // 600x400 landscape
  d.startWrite();
  d.fillScreen(kWhite);
  d.fillRect(0, 0, d.width(), 50, kBlue);
  d.setTextDatum(top_left);
  d.setFont(&fonts::FreeSansBold12pt7b);
  d.setTextColor(kWhite, kBlue);
  d.drawString("PaperColor sensors", 16, 14);
  const lgfx::IFont* big = &fonts::FreeSansBold18pt7b;
  const lgfx::IFont* small = &fonts::FreeSansBold12pt7b;
  char buf[48];
  row(66, "Time", v.time, kBlack, big);
  if (v.shtOk) snprintf(buf, sizeof(buf), "%.1f C", v.temperatureC);
  else snprintf(buf, sizeof(buf), "SHT40 error");
  row(118, "Temperature", buf, v.shtOk ? kRed : kBlack, big);
  if (v.shtOk) snprintf(buf, sizeof(buf), "%.0f %%RH", v.humidityPct);
  row(170, "Humidity", v.shtOk ? buf : "-", kBlue, big);
  snprintf(buf, sizeof(buf), "%d mV  %d%%", v.batteryMv, v.batteryPct);
  row(222, "Battery", buf, kGreen, big);
  row(280, "Last button", v.lastButton, kBlack, small);
  row(322, "LEDs 0 / 1", v.leds, kBlack, small);
  d.setFont(&fonts::Font2);
  d.setTextColor(kBlack, kWhite);
  snprintf(buf, sizeof(buf), "draw #%lu   A redraw  B hold LEDs  C next colour", (unsigned long)++gDrawCount);
  d.drawString(buf, 24, 372);
  d.endWrite();
}

}  // namespace

void begin() {
  M5.Display.setAutoDisplay(false);
  M5.Display.setEpdMode(epd_mode_t::epd_fastest);
}

void request(const char* reason) {
  kvlog("screen_request", "reason=%s deferred=%d", reason, gRefreshing);
  gRequested = true;
  gReason = reason;
}

void poll(void (*collect)(Values*)) {
  if (gRefreshing) {
    const bool busy = M5.Display.displayBusy();
    if (busy && millis() - gStartMs < kRefreshTimeoutMs) return;
    gRefreshing = false;
    kvlog("screen_done", "draw=%lu refresh_ms=%lu timeout=%d", (unsigned long)gDrawCount,
          (unsigned long)(millis() - gStartMs), busy);
  }
  if (!gRequested || M5.Display.displayBusy()) return;
  gRequested = false;
  Values v{};
  collect(&v);
  draw(v);
  gStartMs = millis();
  M5.Display.display();
  gRefreshing = true;
  kvlog("screen_start", "draw=%lu reason=%s transfer_ms=%lu", (unsigned long)gDrawCount, gReason,
        (unsigned long)(millis() - gStartMs));
}

}  // namespace dashboard
