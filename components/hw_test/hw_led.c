#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"

#define LED_MODE      LEDC_LOW_SPEED_MODE
#define LED_TIMER     LEDC_TIMER_0
#define LED_FREQ_HZ   5000
#define LED_RES       LEDC_TIMER_8_BIT
#define LED_DUTY_MAX  255

enum { LED_R, LED_G, LED_B, LED_N };

static const int led_gpio[LED_N] = { 38, 47, 2 };
static const ledc_channel_t led_ch[LED_N] = { LEDC_CHANNEL_0, LEDC_CHANNEL_1, LEDC_CHANNEL_2 };
static const char *led_name[LED_N] = { "RED", "GREEN", "BLUE" };
static bool led_ready;
static bool led_inverted;

static void led_init(bool inverted)
{
    if (led_ready && inverted == led_inverted) {
        return;
    }
    ledc_timer_config_t t = {
        .speed_mode = LED_MODE,
        .duty_resolution = LED_RES,
        .timer_num = LED_TIMER,
        .freq_hz = LED_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    for (int i = 0; i < LED_N; i++) {
        ledc_channel_config_t c = {
            .gpio_num = led_gpio[i],
            .speed_mode = LED_MODE,
            .channel = led_ch[i],
            .timer_sel = LED_TIMER,
            .duty = 0,
            .hpoint = 0,
            .flags.output_invert = inverted ? 1 : 0,
        };
        ESP_ERROR_CHECK(ledc_channel_config(&c));
    }
    if (!led_ready) {
        ESP_ERROR_CHECK(ledc_fade_func_install(0));
    }
    led_ready = true;
    led_inverted = inverted;
}

static void led_set(int i, uint32_t duty)
{
    ESP_ERROR_CHECK(ledc_set_duty(LED_MODE, led_ch[i], duty));
    ESP_ERROR_CHECK(ledc_update_duty(LED_MODE, led_ch[i]));
}

static void led_all_off(void)
{
    for (int i = 0; i < LED_N; i++) {
        led_set(i, 0);
    }
}

static void led_fade(int i, uint32_t target, int ms)
{
    ESP_ERROR_CHECK(ledc_set_fade_with_time(LED_MODE, led_ch[i], target, ms));
    ESP_ERROR_CHECK(ledc_fade_start(LED_MODE, led_ch[i], LEDC_FADE_WAIT_DONE));
}

int hw_led_cmd(int argc, char **argv)
{
    bool inv = argc > 1 && strcmp(argv[1], "inv") == 0;
    led_init(inv);
    printf("LED test start pwm=%d Hz res=8 bit inverted=%d\n", LED_FREQ_HZ, inv);
    led_all_off();

    for (int i = 0; i < LED_N; i++) {
        printf("STEP %s ON gpio=%d duty=%d\n", led_name[i], led_gpio[i], LED_DUTY_MAX);
        led_set(i, LED_DUTY_MAX);
        vTaskDelay(pdMS_TO_TICKS(1000));
        led_set(i, 0);
    }

    for (int i = 0; i < LED_N; i++) {
        printf("STEP %s FADE 0->255->0\n", led_name[i]);
        led_fade(i, LED_DUTY_MAX, 1000);
        led_fade(i, 0, 1000);
    }

    printf("STEP WHITE ON\n");
    for (int i = 0; i < LED_N; i++) {
        led_set(i, LED_DUTY_MAX);
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
    led_all_off();
    printf("LED test done\n");
    return 0;
}

int hw_rgb_cmd(int argc, char **argv)
{
    if (argc < 4) {
        printf("usage: rgb <r> <g> <b> [inv]\n");
        return 1;
    }
    bool inv = argc > 4 && strcmp(argv[4], "inv") == 0;
    led_init(inv);
    for (int i = 0; i < LED_N; i++) {
        int v = atoi(argv[i + 1]);
        if (v < 0) {
            v = 0;
        }
        if (v > LED_DUTY_MAX) {
            v = LED_DUTY_MAX;
        }
        led_set(i, (uint32_t)v);
        printf("SET %s gpio=%d duty=%d\n", led_name[i], led_gpio[i], v);
    }
    return 0;
}
