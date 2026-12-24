#include <stdio.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"

#define BTN_GPIO         21
#define BTN_DEBOUNCE_US  30000

int hw_btn_cmd(int argc, char **argv)
{
    int sec = argc > 1 ? atoi(argv[1]) : 10;
    if (sec <= 0 || sec > 60) {
        sec = 10;
    }
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BTN_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));
    esp_rom_delay_us(100);

    int raw = gpio_get_level(BTN_GPIO);
    int stable = raw;
    printf("BTN gpio=%d pull-up debounce=%d ms listen=%d s initial=%s\n", BTN_GPIO, BTN_DEBOUNCE_US / 1000, sec,
           stable ? "RELEASED" : "PRESSED");
    int64_t t0 = esp_timer_get_time();
    int64_t end = t0 + (int64_t)sec * 1000000;
    int64_t changed_at = t0;
    int64_t pressed_at = t0;
    int raw_edges = 0;
    int presses = 0;
    int spin = 0;

    while (esp_timer_get_time() < end) {
        esp_rom_delay_us(500);
        if (++spin >= 16) {
            spin = 0;
            vTaskDelay(1);
        }
        int64_t t = esp_timer_get_time();
        int now = gpio_get_level(BTN_GPIO);
        if (now != raw) {
            raw = now;
            raw_edges++;
            changed_at = t;
        }
        if (raw != stable && t - changed_at >= BTN_DEBOUNCE_US) {
            stable = raw;
            if (stable == 0) {
                presses++;
                pressed_at = changed_at;
                printf("BTN t=%lld ms PRESSED\n", (long long)((changed_at - t0) / 1000));
            } else {
                printf("BTN t=%lld ms RELEASED held=%lld ms\n", (long long)((changed_at - t0) / 1000),
                       (long long)((changed_at - pressed_at) / 1000));
            }
        }
    }
    printf("BTN presses=%d raw_edges=%d final=%s\n", presses, raw_edges, stable ? "RELEASED" : "PRESSED");
    printf("BTN test done\n");
    return 0;
}
