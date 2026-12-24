#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define POWER_WAKE_GPIO 19
#define POWER_MOTOR_GPIO 45
#define POWER_BUTTON_GPIO 21

void power_boot(void);
esp_err_t power_normal_mode(void);
void power_dump(void);
const char *power_wake_cause(void);
bool power_woke_from_deep_sleep(void);
bool power_woke_by_button(void);
void power_deep_sleep(uint32_t timer_s, bool sound_wake, bool button_wake) __attribute__((noreturn));
