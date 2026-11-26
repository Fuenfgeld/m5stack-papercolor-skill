#include "leds.h"

#include <M5Unified.h>

#include "kvlog.h"

namespace leds {
namespace {

struct Pair {
  const char* name0;
  uint32_t rgb0;
  const char* name1;
  uint32_t rgb1;
};
constexpr Pair kSequence[] = {
    {"red", 0xFF0000, "off", 0x000000},     {"off", 0x000000, "red", 0xFF0000},
    {"green", 0x00FF00, "green", 0x00FF00}, {"blue", 0x0000FF, "blue", 0x0000FF},
    {"white", 0xFFFFFF, "yellow", 0xFFFF00}, {"magenta", 0xFF00FF, "cyan", 0x00FFFF},
    {"off", 0x000000, "off", 0x000000},
};
size_t gIndex = 0;
const Pair* gCurrent = nullptr;
bool gHold = false;

void apply(const Pair& p) {
  gCurrent = &p;
  M5.Led.setColor(0, p.rgb0);
  M5.Led.setColor(1, p.rgb1);
  M5.Led.display();
  kvlog("led", "led0=%s led0_rgb=%06lX led1=%s led1_rgb=%06lX", p.name0, (unsigned long)p.rgb0, p.name1,
        (unsigned long)p.rgb1);
}

}  // namespace

void begin(uint8_t brightness) {
  M5.Led.setAutoDisplay(false);
  M5.Led.setBrightness(brightness);
  kvlog("led_init", "enabled=%d count=%u brightness=%u type=%d", M5.Led.isEnabled(), (unsigned)M5.Led.getCount(),
        brightness, (int)M5.Led.getLedType(0));
}

void step() {
  apply(kSequence[gIndex]);
  gIndex = (gIndex + 1) % (sizeof(kSequence) / sizeof(kSequence[0]));
}

void setHold(bool hold) {
  gHold = hold;
  kvlog("led_hold", "hold=%d", hold);
}

bool held() { return gHold; }

void currentNames(char* buf, size_t len) {
  if (gCurrent) snprintf(buf, len, "%s / %s", gCurrent->name0, gCurrent->name1);
  else snprintf(buf, len, "not started");
}

void off() { apply(kSequence[sizeof(kSequence) / sizeof(kSequence[0]) - 1]); }

}  // namespace leds
