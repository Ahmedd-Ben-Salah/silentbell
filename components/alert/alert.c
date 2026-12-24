#include <stdbool.h>
#include "alert.h"
#include "audio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define LED_MODE        LEDC_LOW_SPEED_MODE
#define LED_TIMER       LEDC_TIMER_0
#define MOTOR_TIMER     LEDC_TIMER_1
#define MOTOR_CH        LEDC_CHANNEL_3
#define MOTOR_GPIO      45
#define PWM_HZ          5000
#define STEP_MS         50
#define MOTOR_GUARD_MS  200
#define CMD_STOP        (-1)
#define CMD_MANUAL      (-2)

static const char *TAG = "alert";
static const int led_gpio[3] = { 38, 47, 2 };
static const ledc_channel_t led_ch[3] = { LEDC_CHANNEL_0, LEDC_CHANNEL_1, LEDC_CHANNEL_2 };

typedef struct {
    int total_ms;
    int led_on_ms;
    int led_off_ms;
    int vib_on_ms;
    int vib_off_ms;
    int vib_count;
} pattern_t;

static const pattern_t patterns[SB_CLASS_N] = {
    [SB_CLASS_FIRE] = { 10000, 250, 250, 300, 200, 20 },
    [SB_CLASS_DOORBELL] = { 5000, 5000, 0, 300, 300, 3 },
    [SB_CLASS_BABY] = { 8000, 600, 400, 300, 400, 4 },
    [SB_CLASS_CALL] = { 10000, 500, 500, 500, 500, 10 },
    [SB_CLASS_SOS] = { 15000, 300, 300, 500, 500, 10 },
};

static const int rank[SB_CLASS_N] = {
    [SB_CLASS_FIRE] = 3,
    [SB_CLASS_BABY] = 2,
    [SB_CLASS_DOORBELL] = 1,
    [SB_CLASS_CALL] = 0,
    [SB_CLASS_SOS] = 2,
};

static QueueHandle_t cmd_q;
static volatile int current = CMD_STOP;
static sb_alert_t manual;

static void pwm_set(ledc_channel_t ch, uint32_t duty)
{
    ledc_set_duty(LED_MODE, ch, duty);
    ledc_update_duty(LED_MODE, ch);
}

static void outputs(const sb_alert_t *a, bool led_on, bool vib_on)
{
    pwm_set(led_ch[0], led_on ? a->r : 0);
    pwm_set(led_ch[1], led_on ? a->g : 0);
    pwm_set(led_ch[2], led_on ? a->b : 0);
    pwm_set(MOTOR_CH, vib_on ? a->vib : 0);
}

static void alert_task(void *arg)
{
    sb_alert_t off = { 0 };
    int cmd;
    for (;;) {
        if (xQueueReceive(cmd_q, &cmd, portMAX_DELAY) != pdTRUE) {
            continue;
        }
    restart:
        if (cmd == CMD_MANUAL) {
            outputs(&manual, true, false);
            current = CMD_STOP;
            continue;
        }
        if (cmd == CMD_STOP || cmd < 0 || cmd >= SB_CLASS_N) {
            outputs(&off, false, false);
            current = CMD_STOP;
            continue;
        }
        current = cmd;
        sb_config_t cfg;
        config_get(&cfg);
        sb_alert_t a = cfg.alert[cmd];
        const pattern_t *p = &patterns[cmd];
        int led_period = p->led_on_ms + p->led_off_ms;
        int vib_period = p->vib_on_ms + p->vib_off_ms;
        bool vib_was = false;
        for (int t = 0; t < p->total_ms; t += STEP_MS) {
            bool led_on = led_period == 0 || p->led_off_ms == 0 || (t % led_period) < p->led_on_ms;
            bool vib_on = false;
            if (a.vib > 0 && p->vib_count > 0 && vib_period > 0 && t / vib_period < p->vib_count) {
                vib_on = (t % vib_period) < p->vib_on_ms;
            }
            if (vib_on && !vib_was) {
                audio_mute_ms(p->vib_on_ms + MOTOR_GUARD_MS);
            }
            vib_was = vib_on;
            outputs(&a, led_on, vib_on);
            int next;
            if (xQueueReceive(cmd_q, &next, pdMS_TO_TICKS(STEP_MS)) == pdTRUE) {
                if (next < 0 || next == cmd || rank[next] > rank[cmd]) {
                    if (vib_was) {
                        audio_mute_ms(MOTOR_GUARD_MS);
                    }
                    cmd = next;
                    goto restart;
                }
            }
        }
        if (vib_was) {
            audio_mute_ms(MOTOR_GUARD_MS);
        }
        outputs(&off, false, false);
        current = CMD_STOP;
    }
}

esp_err_t alert_init(void)
{
    if (cmd_q != NULL) {
        return ESP_OK;
    }
    ledc_timer_config_t lt = {
        .speed_mode = LED_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num = LED_TIMER,
        .freq_hz = PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&lt));
    lt.timer_num = MOTOR_TIMER;
    ESP_ERROR_CHECK(ledc_timer_config(&lt));
    for (int i = 0; i < 3; i++) {
        ledc_channel_config_t c = {
            .gpio_num = led_gpio[i],
            .speed_mode = LED_MODE,
            .channel = led_ch[i],
            .timer_sel = LED_TIMER,
            .duty = 0,
            .hpoint = 0,
        };
        ESP_ERROR_CHECK(ledc_channel_config(&c));
    }
    ledc_channel_config_t m = {
        .gpio_num = MOTOR_GPIO,
        .speed_mode = LED_MODE,
        .channel = MOTOR_CH,
        .timer_sel = MOTOR_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&m));
    cmd_q = xQueueCreate(4, sizeof(int));
    xTaskCreatePinnedToCore(alert_task, "alert", 3072, NULL, 6, NULL, 0);
    ESP_LOGI(TAG, "ready");
    return ESP_OK;
}

void alert_trigger(sb_class_t cls)
{
    if (cmd_q == NULL || cls >= SB_CLASS_N) {
        return;
    }
    int cmd = (int)cls;
    xQueueSend(cmd_q, &cmd, 0);
}

void alert_stop(void)
{
    if (cmd_q == NULL) {
        return;
    }
    int cmd = CMD_STOP;
    xQueueSend(cmd_q, &cmd, 0);
}

bool alert_active(sb_class_t *cls)
{
    int c = current;
    if (c == CMD_STOP) {
        return false;
    }
    if (cls != NULL) {
        *cls = (sb_class_t)c;
    }
    return true;
}

void alert_show(uint8_t r, uint8_t g, uint8_t b)
{
    if (cmd_q == NULL) {
        return;
    }
    manual = (sb_alert_t){ r, g, b, 0 };
    int cmd = CMD_MANUAL;
    xQueueSend(cmd_q, &cmd, 0);
}
