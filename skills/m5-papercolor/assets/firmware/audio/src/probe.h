// Measurement helpers for the audio firmware.
//
// pinHz(): counts rising edges on a GPIO with the PCNT peripheral while another peripheral
// drives the pin (the pin's input buffer is enabled and routed through the GPIO matrix, the
// output routing is left alone). Used to measure the real I2S LRCK (= frame rate) that
// M5Unified programs, independently of how many samples reach the buffer.
#pragma once

#include <driver/gpio.h>

#include <cstdint>

namespace probe {

// Rising edges per second on `pin` over `windowMs` (keep edges < 32767 per window).
float pinHz(gpio_num_t pin, uint32_t windowMs);

// Non-blocking variant: start counting rising edges on `pin`, read the count later
// (saturates at 32767).
void countStart(gpio_num_t pin);
int countRead();

}  // namespace probe
