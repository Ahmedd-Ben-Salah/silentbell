#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "esp_camera.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "hw_test.h"

static bool cam_ready;

static const camera_config_t cam_cfg = {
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
    .jpeg_quality = 12,
    .fb_count = 1,
    .fb_location = CAMERA_FB_IN_PSRAM,
    .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
};

int hw_cam_cmd(int argc, char **argv)
{
    printf("CAM psram_init=%d psram_size=%u bytes free_psram=%u bytes\n", esp_psram_is_initialized(),
           (unsigned)esp_psram_get_size(), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    if (!cam_ready) {
        esp_err_t err = esp_camera_init(&cam_cfg);
        printf("CAM init=%s (0x%x)\n", esp_err_to_name(err), err);
        if (err != ESP_OK) {
            return 1;
        }
        sensor_t *fs = esp_camera_sensor_get();
        if (fs != NULL) {
            fs->set_vflip(fs, 1);
            fs->set_hmirror(fs, 1);
        }
        cam_ready = true;
    }
    sensor_t *s = esp_camera_sensor_get();
    if (s == NULL) {
        printf("CAM sensor=NULL\n");
        return 1;
    }
    printf("CAM sensor PID=0x%04x VER=0x%02x MIDH=0x%02x MIDL=0x%02x %s\n", s->id.PID, s->id.VER, s->id.MIDH,
           s->id.MIDL, s->id.PID == OV3660_PID ? "OV3660" : "unexpected");

    for (int i = 0; i < 3; i++) {
        int64_t t = esp_timer_get_time();
        camera_fb_t *fb = esp_camera_fb_get();
        int64_t dt = esp_timer_get_time() - t;
        if (fb == NULL) {
            printf("CAM frame %d capture failed\n", i);
            return 1;
        }
        bool soi = fb->len > 2 && fb->buf[0] == 0xFF && fb->buf[1] == 0xD8;
        bool eoi = fb->len > 2 && fb->buf[fb->len - 2] == 0xFF && fb->buf[fb->len - 1] == 0xD9;
        printf("CAM frame %d %ux%u format=%d len=%u bytes jpeg_soi=%d jpeg_eoi=%d time=%lld ms\n", i,
               (unsigned)fb->width, (unsigned)fb->height, fb->format, (unsigned)fb->len, soi, eoi,
               (long long)(dt / 1000));
        if (i == 2 && argc > 1 && strcmp(argv[1], "dump") == 0) {
            printf("CAM DUMP BEGIN %u\n", (unsigned)fb->len);
            for (size_t k = 0; k < fb->len; k += 64) {
                printf("CAM HEX ");
                for (size_t j = k; j < k + 64 && j < fb->len; j++) {
                    printf("%02x", fb->buf[j]);
                }
                printf("\n");
            }
            printf("CAM DUMP END\n");
        }
        esp_camera_fb_return(fb);
    }
    printf("CAM test done\n");
    return 0;
}
