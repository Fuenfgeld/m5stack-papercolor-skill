// PaperColor display baseline.
// Screens (advance with any of buttons A/B/C once the refresh has finished):
//   1. six colour bars, portrait (rotation 0, 400x600)
//   2. typography / lines / checkerboards, landscape (rotation 1, 600x400)
//   3. partial-window update of a 200x100 box on top of screen 2
// Every refresh is timed: draw (framebuffer), transfer (display() call), busy (BUSY low).
#include <M5Unified.h>

// Exact RGB values of the six panel colours, copied from epd_palette[] in
// M5GFX/src/lgfx/v1/panel/Panel_ED2208.inl. Using them avoids any colour mapping error.
struct EpdColour {
  const char* name;
  uint32_t rgb;  // 0xRRGGBB
  uint8_t index; // native 4-bit panel value
};
static constexpr EpdColour kColours[] = {
    {"BLACK", 0x000000, 0x0}, {"WHITE", 0xFFFFFF, 0x1}, {"RED", 0xBF0000, 0x3},
    {"YELLOW", 0xFFF338, 0x2}, {"BLUE", 0x6440FF, 0x5}, {"GREEN", 0x438A1C, 0x6},
};
static constexpr uint32_t C_BLACK = 0x000000, C_WHITE = 0xFFFFFF, C_RED = 0xBF0000;
static constexpr uint32_t C_YELLOW = 0xFFF338, C_BLUE = 0x6440FF, C_GREEN = 0x438A1C;

static constexpr gpio_num_t PIN_EPD_BUSY = GPIO_NUM_11;
static constexpr uint32_t REFRESH_GUARD_MS = 60000;

static auto& dsp = M5.Display;
static int screen = 0;
static int partialCount = 0;

static void logf(const char* fmt, ...) {
  char buf[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  Serial.printf("[%8lu] %s\n", (unsigned long)millis(), buf);
}

static bool pollButtons() {
  M5.update();
  bool advance = false;
  struct { m5::Button_Class& btn; const char* name; } btns[] = {
      {M5.BtnA, "A(G10)"}, {M5.BtnB, "B(G9)"}, {M5.BtnC, "C(G1)"}, {M5.BtnPWR, "PWR"}};
  for (auto& b : btns) {
    if (b.btn.wasPressed()) logf("button %s pressed", b.name);
    if (b.btn.wasReleased()) logf("button %s released", b.name);
    if (b.btn.wasHold()) logf("button %s hold", b.name);
    if (b.btn.wasClicked()) {
      logf("button %s clicked", b.name);
      if (&b.btn != &M5.BtnPWR) advance = true;
    }
  }
  return advance;
}

// Sends the modified region to the panel and waits for BUSY, logging timings.
static void timedRefresh(const char* label, uint32_t drawMs) {
  logf("%s: BUSY pin before display() = %d", label, digitalRead(PIN_EPD_BUSY));
  const uint32_t t0 = millis();
  dsp.display();
  const uint32_t t1 = millis();
  const bool busyAfterCall = dsp.displayBusy();
  while (dsp.displayBusy() && millis() - t1 < REFRESH_GUARD_MS) {
    if (pollButtons()) logf("  (click ignored: refresh in progress)");
    delay(10);
  }
  const uint32_t t2 = millis();
  logf("REFRESH %s: draw=%lu ms transfer=%lu ms busy=%lu ms total(display->idle)=%lu ms busySeen=%d",
       label, (unsigned long)drawMs, (unsigned long)(t1 - t0), (unsigned long)(t2 - t1),
       (unsigned long)(t2 - t0), busyAfterCall);
}

static void drawColourBars() {
  dsp.setRotation(0);
  const int w = dsp.width(), h = dsp.height();
  logf("screen 1 colour bars: rotation=%d size=%dx%d", dsp.getRotation(), w, h);
  dsp.fillScreen(C_WHITE);
  for (int i = 0; i < 6; ++i) {
    const auto& c = kColours[i];
    const int x0 = i * w / 6, x1 = (i + 1) * w / 6;
    dsp.fillRect(x0, 0, x1 - x0, h, c.rgb);
    const bool dark = (c.rgb == C_BLACK || c.rgb == C_RED || c.rgb == C_BLUE || c.rgb == C_GREEN);
    dsp.setTextColor(dark ? C_WHITE : C_BLACK);
    dsp.setTextDatum(top_center);
    dsp.setFont(&fonts::Font2);
    dsp.drawString(c.name, (x0 + x1) / 2, 12);
    char line[24];
    snprintf(line, sizeof(line), "idx %u", c.index);
    dsp.drawString(line, (x0 + x1) / 2, 34);
    dsp.setFont(&fonts::Font0);
    snprintf(line, sizeof(line), "%02lX%02lX%02lX", (c.rgb >> 16) & 0xFF, (c.rgb >> 8) & 0xFF, c.rgb & 0xFF);
    dsp.drawString(line, (x0 + x1) / 2, 56);
    dsp.setFont(&fonts::Font2);
    dsp.drawString(c.name, (x0 + x1) / 2, h - 28);
  }
  dsp.setTextDatum(middle_center);
  dsp.setTextColor(C_BLACK, C_WHITE);
  dsp.setFont(&fonts::Font2);
  dsp.drawString(" 1/3 rot0 400x600  TOP ", w / 2, h / 2);
}

static void checker(int x, int y, int size, int cell, uint32_t a, uint32_t b) {
  for (int cy = 0; cy < size; cy += cell)
    for (int cx = 0; cx < size; cx += cell)
      dsp.fillRect(x + cx, y + cy, cell, cell, ((cx / cell + cy / cell) & 1) ? b : a);
}

static void drawTypography() {
  dsp.setRotation(1);
  const int w = dsp.width(), h = dsp.height();
  logf("screen 2 typography: rotation=%d size=%dx%d", dsp.getRotation(), w, h);
  dsp.fillScreen(C_WHITE);
  dsp.setTextDatum(top_left);

  struct Row { const lgfx::IFont* font; float scale; int y; const char* text; };
  const Row rows[] = {
      {&fonts::Font0, 1, 4, "Font0 x1 (8px): The quick brown fox 0123456789 @#&"},
      {&fonts::Font0, 2, 16, "Font0 x2 (16px): Quick fox 0123"},
      {&fonts::Font2, 1, 36, "Font2 (16px): The quick brown fox 0123456789"},
      {&fonts::Font4, 1, 56, "Font4 (26px): Quick fox 0123"},
      {&fonts::FreeSans9pt7b, 1, 86, "FreeSans9pt: The quick brown fox 0123"},
      {&fonts::FreeSans12pt7b, 1, 108, "FreeSans12pt: Quick brown 0123"},
      {&fonts::FreeSans18pt7b, 1, 136, "FreeSans18pt: Quick 01"},
  };
  dsp.setTextColor(C_BLACK, C_WHITE);
  for (const auto& r : rows) {
    dsp.setFont(r.font);
    dsp.setTextSize(r.scale);
    dsp.drawString(r.text, 4, r.y);
  }
  dsp.setTextSize(1);

  // Coloured text on white: 8px, 16px and 9pt per colour.
  const uint32_t textColours[] = {C_RED, C_YELLOW, C_BLUE, C_GREEN};
  const char* names[] = {"RED", "YELLOW", "BLUE", "GREEN"};
  for (int i = 0; i < 4; ++i) {
    const int y = 182 + i * 26;
    dsp.setTextColor(textColours[i], C_WHITE);
    dsp.setFont(&fonts::Font0);
    dsp.drawString(names[i], 4, y + 4);
    dsp.drawString("8px abc 0123", 48, y + 4);
    dsp.setFont(&fonts::Font2);
    dsp.drawString("16px abc 0123", 130, y);
    dsp.setFont(&fonts::FreeSans9pt7b);
    dsp.drawString("9pt abc 0123", 250, y);
  }

  // White on black and black on yellow strips.
  dsp.fillRect(0, 290, 390, 30, C_BLACK);
  dsp.setTextColor(C_WHITE, C_BLACK);
  dsp.setFont(&fonts::Font0);
  dsp.drawString("W/B 8px 0123", 4, 300);
  dsp.setFont(&fonts::Font2);
  dsp.drawString("W/B 16px 0123", 100, 297);
  dsp.setFont(&fonts::FreeSans9pt7b);
  dsp.drawString("W/B 9pt 0123", 240, 297);
  dsp.fillRect(0, 322, 390, 30, C_BLUE);
  dsp.setTextColor(C_YELLOW, C_BLUE);
  dsp.setFont(&fonts::Font0);
  dsp.drawString("Y/Bl 8px 0123", 4, 332);
  dsp.setFont(&fonts::Font2);
  dsp.drawString("Y/Bl 16px 0123", 100, 329);
  dsp.setFont(&fonts::FreeSans9pt7b);
  dsp.drawString("W/Bl 9pt", 240, 329);  // drawn below in white for contrast check
  dsp.setTextColor(C_WHITE, C_BLUE);
  dsp.drawString("W/Bl 9pt", 240, 329);

  // Lines: horizontal 1/2/3 px in black, red, blue (right half, x 400..590).
  dsp.setFont(&fonts::Font0);
  dsp.setTextColor(C_BLACK, C_WHITE);
  dsp.drawString("H lines 1/2/3px: black red blue", 400, 2);
  const uint32_t lineColours[] = {C_BLACK, C_RED, C_BLUE};
  for (int c = 0; c < 3; ++c)
    for (int t = 1; t <= 3; ++t) dsp.fillRect(400, 14 + c * 24 + (t - 1) * 7, 190, t, lineColours[c]);
  // Vertical 1/2/3 px lines in black, red, blue, green, yellow.
  dsp.drawString("V lines 1/2/3px: K R B G Y", 400, 88);
  const uint32_t vColours[] = {C_BLACK, C_RED, C_BLUE, C_GREEN, C_YELLOW};
  for (int c = 0; c < 5; ++c)
    for (int t = 1; t <= 3; ++t) dsp.fillRect(404 + c * 38 + (t - 1) * 8, 100, t, 64, vColours[c]);

  // Checkerboards: 1, 2, 4 px cells.
  dsp.drawString("checker K/W 1px 2px 4px", 400, 172);
  checker(404, 184, 56, 1, C_BLACK, C_WHITE);
  checker(468, 184, 56, 2, C_BLACK, C_WHITE);
  checker(532, 184, 56, 4, C_BLACK, C_WHITE);
  dsp.drawString("1px: R/W  B/W  G/Y", 400, 248);
  checker(404, 260, 56, 1, C_RED, C_WHITE);
  checker(468, 260, 56, 1, C_BLUE, C_WHITE);
  checker(532, 260, 56, 1, C_GREEN, C_YELLOW);
  dsp.drawString("2px: R/W  B/W  G/Y", 400, 324);
  checker(404, 336, 56, 2, C_RED, C_WHITE);
  checker(468, 336, 56, 2, C_BLUE, C_WHITE);
  checker(532, 336, 56, 2, C_GREEN, C_YELLOW);

  dsp.setFont(&fonts::Font2);
  dsp.setTextColor(C_BLACK, C_WHITE);
  dsp.drawString("2/3 rot1 600x400  TOP-LEFT", 4, h - 22);
}

static void drawPartialBox() {
  ++partialCount;
  logf("screen 3 partial box #%d (200x100 at 200,150, rotation %d)", partialCount, dsp.getRotation());
  dsp.fillRect(200, 150, 200, 100, C_WHITE);
  dsp.drawRect(200, 150, 200, 100, C_BLACK);
  dsp.drawRect(201, 151, 198, 98, C_RED);
  dsp.setTextDatum(middle_center);
  dsp.setFont(&fonts::FreeSans12pt7b);
  dsp.setTextColor(C_RED, C_WHITE);
  char buf[32];
  snprintf(buf, sizeof(buf), "partial #%d", partialCount);
  dsp.drawString(buf, 300, 185);
  dsp.setFont(&fonts::Font2);
  dsp.setTextColor(C_BLUE, C_WHITE);
  dsp.drawString("3/3 only this box", 300, 222);
}

static void showScreen(int s) {
  const uint32_t t0 = millis();
  const char* label = "";
  switch (s) {
    case 0: drawColourBars(); label = "screen1_colour_bars"; break;
    case 1: drawTypography(); label = "screen2_typography"; break;
    default: drawPartialBox(); label = "screen3_partial_200x100"; break;
  }
  timedRefresh(label, millis() - t0);
  logf("screen %d shown; click A/B/C for next", s + 1);
}

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  cfg.clear_display = false;  // true makes begin() start a full white refresh (~30 s)
  const uint32_t t0 = millis();
  M5.begin(cfg);
  const uint32_t beginMs = millis() - t0;
  const uint32_t w0 = millis();
  while (!Serial && millis() - w0 < 3000) delay(10);
  delay(300);

  Serial.println("\n===== PaperColor display test =====");
  logf("M5.begin(clear_display=false) took %lu ms; board=%d", (unsigned long)beginMs, (int)M5.getBoard());
  logf("isEPD=%d colorDepth=%d (bits) autoDisplay(default)=%d epdMode(default)=%d", dsp.isEPD(),
       (int)dsp.getColorDepth(), dsp.getPanel()->getAutoDisplay(), (int)dsp.getEpdMode());
  for (int r = 0; r < 4; ++r) {
    dsp.setRotation(r);
    logf("rotation %d -> %dx%d", r, dsp.width(), dsp.height());
  }
  // auto display would start a 15-30 s refresh after every un-batched draw call.
  dsp.setAutoDisplay(false);
  // epd_fastest = nearest palette colour, no dithering: solid colours stay solid.
  dsp.setEpdMode(epd_mode_t::epd_fastest);
  logf("set autoDisplay=%d epdMode=%d; free psram=%lu", dsp.getPanel()->getAutoDisplay(), (int)dsp.getEpdMode(),
       (unsigned long)ESP.getFreePsram());
  showScreen(screen);
}

// Serial commands (for testing without hands on the board):
//   n = next screen (same as a button click)
//   q = toggle epd mode quality <-> fastest and redraw the current screen
static int pollSerial() {
  while (Serial.available()) {
    const int c = Serial.read();
    if (c == 'n' || c == 'q') {
      logf("serial command '%c'", c);
      return c;
    }
  }
  return 0;
}

void loop() {
  const int cmd = pollSerial();
  if (cmd == 'q') {
    const bool toQuality = dsp.getEpdMode() != epd_mode_t::epd_quality;
    dsp.setEpdMode(toQuality ? epd_mode_t::epd_quality : epd_mode_t::epd_fastest);
    logf("epdMode now %d (%s)", (int)dsp.getEpdMode(), toQuality ? "quality" : "fastest");
    showScreen(screen);
  } else if (pollButtons() || cmd == 'n') {
    screen = (screen + 1) % 3;
    showScreen(screen);
  }
  delay(10);
}
