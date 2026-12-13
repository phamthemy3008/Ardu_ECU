#pragma once
#include "Arduino.h"
typedef struct { uint32_t timeout_ms; uint32_t idle_core_mask; bool trigger_panic; } esp_task_wdt_config_t;
extern esp_task_wdt_config_t simTwdtCfg;
extern int simTwdtReconfigCalls;
inline esp_err_t esp_task_wdt_reconfigure(const esp_task_wdt_config_t* c) { simTwdtCfg = *c; simTwdtReconfigCalls++; return ESP_OK; }
inline esp_err_t esp_task_wdt_init(const esp_task_wdt_config_t* c) { simTwdtCfg = *c; return ESP_ERR_INVALID_STATE; }
inline esp_err_t esp_task_wdt_reset() { simTwdtLastFeedUs = sim_us; return ESP_OK; }
