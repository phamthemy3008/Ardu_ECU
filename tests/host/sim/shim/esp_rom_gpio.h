#pragma once
#include "Arduino.h"
#include "soc/gpio_sig_map.h"
// GPIO matrix: SIG_GPIO_OUT_IDX = plain GPIO output (level from GPIO_OUT), anything else = a peripheral (LEDC here)
inline void esp_rom_gpio_connect_out_signal(uint32_t gpio, uint32_t sig, bool, bool) {
  pinRoute[gpio] = (sig == SIG_GPIO_OUT_IDX) ? 0 : 1;
  simEvtPush(sig == SIG_GPIO_OUT_IDX ? "route_gpio" : "route_ledc", (int)gpio, (long)sig);
}
