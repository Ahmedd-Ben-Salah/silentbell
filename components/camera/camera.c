#include <stdbool.h>
#include <stdio.h>
#include "camera.h"
#include "esp_camera.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define WARMUP_FRAMES 3

static const char *TAG = "camera";

static const camera_config_t cfg = {
    .pin_pwdn = -1,
    .pin_reset = -1,
    .pin_xclk = 15,
    .pin_sccb_sda = 4,
    .pin_sccb_scl = 5,
    .pin_d7 = 16,
    .pin_d6 = 17,
    .pin_d5 = 18,
    .pin_d4 = 12,
    .pin_d3 = 10,
    .pin_d2 = 8,
    .pin_d1 = 9,
    .pin_d0 = 11,
    .pin_vsync = 6,
    .pin_href = 7,
    .pin_pclk = 13,
    .xclk_freq_hz = 20000000,
    .ledc_timer = LEDC_TIMER_2,
    .ledc_channel = LEDC_CHANNEL_4,
    .pixel_format = PIXFORMAT_JPEG,
    .frame_size = FRAMESIZE_QVGA,
    .jpeg_quality = 10,
    .fb_count = 1,
    .fb_location = CAMERA_FB_IN_PSRAM,
    .grab_mode = CAMERA_GRAB_LATEST,
};

esp_err_t camera_capture_to_file(const char *path, size_t *len)
{
    bool owned = false;
    if (esp_camera_sensor_get() == NULL) {
        esp_err_t err = esp_camera_init(&cfg);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "init %s", esp_err_to_name(err));
            return err;
        }
        owned = true;
        sensor_t *s = esp_camera_sensor_get();
        if (s != NULL) {
            s->set_vflip(s, 1);
            s->set_hmirror(s, 1);
        }
    }
    for (int i = 0; i < WARMUP_FRAMES; i++) {
        camera_fb_t *w = esp_camera_fb_get();
        if (w != NULL) {
            esp_camera_fb_return(w);
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    esp_err_t res = ESP_FAIL;
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb != NULL) {
        FILE *f = fopen(path, "wb");
        if (f != NULL) {
            size_t n = fwrite(fb->buf, 1, fb->len, f);
            fclose(f);
            if (n == fb->len) {
                res = ESP_OK;
                if (len != NULL) {
                    *len = n;
                }
            }
        }
        esp_camera_fb_return(fb);
    }
    if (owned) {
        esp_camera_deinit();
    }
    return res;
}
