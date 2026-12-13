#pragma once
// GPIO interrupt enable/disable of the RPM pin (storm guard hooks); the harness models the pending status.
typedef int gpio_num_t;
int simGpioIntrDisable(int pin);
int simGpioIntrEnable(int pin);
inline int gpio_intr_disable(gpio_num_t p) { return simGpioIntrDisable(p); }
inline int gpio_intr_enable(gpio_num_t p) { return simGpioIntrEnable(p); }
