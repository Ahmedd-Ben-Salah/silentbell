#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"

#define MOTOR_GPIO     45
#define MOTOR_MODE     LEDC_LOW_SPEED_MODE
#define MOTOR_TIMER    LEDC_TIMER_1
#define MOTOR_CH       LEDC_CHANNEL_3
#define MOTOR_FREQ_HZ  5000
#define MOTOR_MAX      255

static bool motor_ready;

static void motor_init(void)
{
    if (motor_ready) {
        return;
    }
    ledc_timer_config_t t = {
        .speed_mode = MOTOR_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num = MOTOR_TIMER,
        .freq_hz = MOTOR_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ledc_channel_config_t c = {
        .gpio_num = MOTOR_GPIO,
        .speed_mode = MOTOR_MODE,
        .channel = MOTOR_CH,
        .timer_sel = MOTOR_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&c));
    motor_ready = true;
}

static void motor_set(uint32_t duty)
{
    ESP_ERROR_CHECK(ledc_set_duty(MOTOR_MODE, MOTOR_CH, duty));
    ESP_ERROR_CHECK(ledc_update_duty(MOTOR_MODE, MOTOR_CH));
}

static void motor_pulses(uint32_t duty, int count, int on_ms, int off_ms)
{
    printf("STEP MOTOR %d pulses duty=%lu (%lu%%) on=%d ms\n", count, (unsigned long)duty,
           (unsigned long)(duty * 100 / MOTOR_MAX), on_ms);
    for (int i = 0; i < count; i++) {
        motor_set(duty);
        vTaskDelay(pdMS_TO_TICKS(on_ms));
        motor_set(0);
        vTaskDelay(pdMS_TO_TICKS(off_ms));
    }
}

int hw_motor_cmd(int argc, char **argv)
{
    motor_init();
    if (argc >= 3) {
        int duty = atoi(argv[1]);
        int ms = atoi(argv[2]);
        if (duty < 0) {
            duty = 0;
        }
        if (duty > MOTOR_MAX) {
            duty = MOTOR_MAX;
        }
        if (ms < 0 || ms > 5000) {
            ms = 1000;
        }
        motor_pulses((uint32_t)duty, 1, ms, 0);
        printf("MOTOR test done\n");
        return 0;
    }
    printf("MOTOR test start gpio=%d pwm=%d Hz res=8 bit\n", MOTOR_GPIO, MOTOR_FREQ_HZ);
    motor_pulses(MOTOR_MAX, 3, 300, 400);
    vTaskDelay(pdMS_TO_TICKS(1500));
    motor_pulses(MOTOR_MAX / 2, 3, 300, 400);
    motor_set(0);
    printf("MOTOR test done\n");
    return 0;
}
