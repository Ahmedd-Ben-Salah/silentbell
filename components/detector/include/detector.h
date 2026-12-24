#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    bool running;
    uint32_t windows;
    uint32_t active;
    uint32_t events[4];
    uint32_t log_drops;
    int64_t worst_us;
    float floor_mv;
} detector_stats_t;

esp_err_t detector_start(void);
esp_err_t detector_stop(void);
void detector_get_stats(detector_stats_t *out);
void detector_set_verbose(bool on);
