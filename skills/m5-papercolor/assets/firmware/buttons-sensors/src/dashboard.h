// One-screen dashboard (time, temperature, humidity, battery, last button, LED colours),
// landscape 600x400.
// Non-blocking: request() draws into the framebuffer and display() starts the
// ~15 s refresh; a request during a refresh is remembered and drawn afterwards
// (with fresh values).
#pragma once

#include <cstdint>

namespace dashboard {

struct Values {
  char time[24];      // "YYYY-MM-DDTHH:MM:SS" or "RTC error"
  bool shtOk;
  float temperatureC;
  float humidityPct;
  int batteryMv;
  int batteryPct;
  char lastButton[24];  // e.g. "B click", "-" when none since boot
  char leds[40];        // e.g. "white / yellow (held)"
};

void begin();
void request(const char* reason);
// Call from loop(); `collect` fills fresh values when a draw actually happens.
void poll(void (*collect)(Values*));

}  // namespace dashboard
