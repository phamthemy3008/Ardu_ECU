#pragma once
#include "Arduino.h"
// esp_timer: periodic callbacks are fired by sim_advance_us() at their simulated times
// (models the esp_timer task on CPU0 running while loop() is stalled).
typedef void (*esp_timer_cb_t)(void* arg);
typedef enum { ESP_TIMER_TASK = 0, ESP_TIMER_ISR = 1 } esp_timer_dispatch_t;
typedef struct { esp_timer_cb_t callback; void* arg; esp_timer_dispatch_t dispatch_method; const char* name; bool skip_unhandled_events; } esp_timer_create_args_t;
struct SimTimer { esp_timer_cb_t cb; void* arg; uint64_t period_us; uint64_t next_us; bool active; std::string name; };
typedef SimTimer* esp_timer_handle_t;
extern std::vector<SimTimer*> simTimers;
extern SimTimer* simTimerNow;   // the timer whose callback is running (nullptr: none)
inline esp_err_t esp_timer_create(const esp_timer_create_args_t* a, esp_timer_handle_t* h) {
  SimTimer* t = new SimTimer{a->callback, a->arg, 0, 0, false, a->name ? a->name : ""};
  simTimers.push_back(t); *h = t; return ESP_OK;
}
inline esp_err_t esp_timer_start_periodic(esp_timer_handle_t t, uint64_t period) { t->period_us = period; t->next_us = sim_us + period; t->active = true; return ESP_OK; }
inline esp_err_t esp_timer_stop(esp_timer_handle_t t) { t->active = false; return ESP_OK; }
inline int64_t esp_timer_get_time() { return (int64_t)sim_us; }
