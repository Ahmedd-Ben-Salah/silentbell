#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"

static const int out_pins[] = { 2, 38, 39, 40, 41, 45, 47, 48 };
#define OUT_N ((int)(sizeof(out_pins) / sizeof(out_pins[0])))

static bool pin_allowed(int g)
{
    for (int i = 0; i < OUT_N; i++) {
        if (out_pins[i] == g) {
            return true;
        }
    }
    return false;
}

static void pin_low(gpio_num_t g)
{
    ESP_ERROR_CHECK(gpio_reset_pin(g));
    ESP_ERROR_CHECK(gpio_set_pull_mode(g, GPIO_FLOATING));
    ESP_ERROR_CHECK(gpio_set_direction(g, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(g, 0));
}

void hw_outputs_off(void)
{
    for (int i = 0; i < OUT_N; i++) {
        pin_low((gpio_num_t)out_pins[i]);
    }
}

int hw_pin_cmd(int argc, char **argv)
{
    int list[OUT_N];
    int n = 0;
    if (argc > 1) {
        for (int i = 1; i < argc && n < OUT_N; i++) {
            int g = atoi(argv[i]);
            if (!pin_allowed(g)) {
                printf("PIN gpio=%d refused\n", g);
                continue;
            }
            list[n++] = g;
        }
    } else {
        for (int i = 0; i < OUT_N; i++) {
            list[n++] = out_pins[i];
        }
    }
    hw_outputs_off();
    for (int i = 0; i < n; i++) {
        gpio_num_t g = (gpio_num_t)list[i];
        printf("PIN gpio=%d blinks=%d\n", list[i], i + 1);
        for (int k = 0; k <= i; k++) {
            gpio_set_level(g, 1);
            vTaskDelay(pdMS_TO_TICKS(400));
            gpio_set_level(g, 0);
            vTaskDelay(pdMS_TO_TICKS(400));
        }
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    printf("PIN test done\n");
    return 0;
}
