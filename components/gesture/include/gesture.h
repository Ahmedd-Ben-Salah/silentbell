#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GESTURE_DIR "/data/signs"

typedef enum {
    GESTURE_PALM = 0,
    GESTURE_FIST,
    GESTURE_LIKE,
    GESTURE_PEACE,
    GESTURE_NONE,
} gesture_t;

typedef struct {
    gesture_t gesture;
    float score;
    int box[4];
    int width;
    int height;
    int64_t decode_us;
    int64_t infer_us;
    int64_t total_us;
} gesture_result_t;

esp_err_t gesture_start(void);
esp_err_t gesture_request(const char *name);
esp_err_t gesture_request_camera(void);
esp_err_t gesture_run_file(const char *name, gesture_result_t *out);
const char *gesture_name(gesture_t g);
const char *gesture_command(gesture_t g);
void gesture_print_memory(void);

#ifdef __cplusplus
}
#endif
