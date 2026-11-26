#include "probe.h"

#include <Arduino.h>
#include <driver/pcnt.h>
#include <esp_rom_gpio.h>
#include <esp_timer.h>
#include <soc/gpio_sig_map.h>
#include <soc/io_mux_reg.h>

namespace probe {
namespace {

constexpr pcnt_unit_t kUnit = PCNT_UNIT_0;
bool gInit = false;

void init() {
  pcnt_config_t c = {};
  c.pulse_gpio_num = PCNT_PIN_NOT_USED;  // routed by hand below, so the pin stays an output
  c.ctrl_gpio_num = PCNT_PIN_NOT_USED;
  c.lctrl_mode = PCNT_MODE_KEEP;
  c.hctrl_mode = PCNT_MODE_KEEP;
  c.pos_mode = PCNT_COUNT_INC;
  c.neg_mode = PCNT_COUNT_DIS;
  c.counter_h_lim = 32767;
  c.counter_l_lim = -1;
  c.unit = kUnit;
  c.channel = PCNT_CHANNEL_0;
  pcnt_unit_config(&c);
  pcnt_filter_disable(kUnit);
  gInit = true;
}

}  // namespace

float pinHz(gpio_num_t pin, uint32_t windowMs) {
  if (!gInit) init();
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[pin]);
  esp_rom_gpio_connect_in_signal(pin, PCNT_SIG_CH0_IN0_IDX, false);
  pcnt_counter_pause(kUnit);
  pcnt_counter_clear(kUnit);
  const int64_t t0 = esp_timer_get_time();
  pcnt_counter_resume(kUnit);
  delay(windowMs);
  pcnt_counter_pause(kUnit);
  const int64_t t1 = esp_timer_get_time();
  int16_t count = 0;
  pcnt_get_counter_value(kUnit, &count);
  return t1 > t0 ? static_cast<float>(count) * 1e6f / static_cast<float>(t1 - t0) : 0.0f;
}

void countStart(gpio_num_t pin) {
  if (!gInit) init();
  PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[pin]);
  esp_rom_gpio_connect_in_signal(pin, PCNT_SIG_CH0_IN0_IDX, false);
  pcnt_counter_pause(kUnit);
  pcnt_counter_clear(kUnit);
  pcnt_counter_resume(kUnit);
}

int countRead() {
  int16_t count = 0;
  pcnt_get_counter_value(kUnit, &count);
  return count;
}

}  // namespace probe
