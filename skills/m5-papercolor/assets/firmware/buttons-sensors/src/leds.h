// The two RGB LEDs on G21, driven through M5.Led.
// M5Unified (M5Unified.inl _setup_led) builds an LED_Strip_Class of 2 LEDs on an
// RMT bus (LedBus_RMT, WS2812-style 10 MHz timing) for board_M5PaperColor. Their
// supply is switched by the M5PM1: Power_Class::begin() calls
// M5pm1.setLDOOutput(true) ("RGB PWR EN") for this board, so M5.begin() powers them.
#pragma once

#include <cstddef>
#include <cstdint>

namespace leds {

void begin(uint8_t brightness);
// Advances both LEDs to the next colour pair of a fixed sequence (call periodically).
void step();
void off();
// Hold freezes the cycle on the current pair so a human can compare it with the screen.
void setHold(bool hold);
bool held();
// "led0 / led1" colour names of the pair currently shown, e.g. "white / yellow".
void currentNames(char* buf, size_t len);

}  // namespace leds
