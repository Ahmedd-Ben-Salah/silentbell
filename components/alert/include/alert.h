#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "storage.h"

esp_err_t alert_init(void);
void alert_trigger(sb_class_t cls);
void alert_stop(void);
bool alert_active(sb_class_t *cls);
void alert_show(uint8_t r, uint8_t g, uint8_t b);
