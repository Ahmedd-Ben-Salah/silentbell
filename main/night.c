#include <stdio.h>
#include "alert.h"
#include "audio.h"
#include "detector.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "night.h"
#include "power.h"
#include "storage.h"

#define NIGHT_PERIOD_S 10
#define LISTEN_MS 2000
#define ACTIVE_MIN 2
#define HOLD_MS 6000
#define AWAKE_MAX_MS 30000
#define BUTTON_AWAKE_MS 30000
#define PUBLISH_WAIT_MS 15000

static const char *TAG = "night";
static RTC_DATA_ATTR uint32_t cycles;
static RTC_DATA_ATTR uint32_t woke_on_sound;
static RTC_DATA_ATTR float floor_saved;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static uint32_t events_total(const detector_stats_t *s)
{
    return s->events[0] + s->events[1] + s->events[2] + s->events[3];
}

static void wait_published(uint32_t before)
{
    int64_t end = now_ms() + PUBLISH_WAIT_MS;
    net_status_t ns;
    while (now_ms() < end) {
        net_get_status(&ns);
        if (ns.mqtt_up && ns.published > before) {
            vTaskDelay(pdMS_TO_TICKS(500));
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    ESP_LOGW(TAG, "event not published before sleep");
}

static void wait_alert_done(void)
{
    int64_t end = now_ms() + 12000;
    while (alert_active(NULL) && now_ms() < end) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void night_run(void)
{
    cycles++;
    int64_t t0 = now_ms();
    bool button = power_woke_by_button();
    ESP_LOGI(TAG, "cycle %lu, wake=%s", (unsigned long)cycles, power_wake_cause());
    if (floor_saved > 0) {
        audio_cls_set_floor_start(floor_saved);
    }
    detector_start();
    if (button) {
        net_start();
        int64_t end = t0 + BUTTON_AWAKE_MS;
        while (now_ms() < end) {
            vTaskDelay(pdMS_TO_TICKS(200));
            sb_config_t cfg;
            config_get(&cfg);
            if (cfg.energy != SB_ENERGY_NIGHT) {
                ESP_LOGI(TAG, "night mode turned off, staying awake");
                return;
            }
        }
    } else {
        vTaskDelay(pdMS_TO_TICKS(LISTEN_MS));
        detector_stats_t s;
        detector_get_stats(&s);
        if (s.active >= ACTIVE_MIN) {
            woke_on_sound++;
            uint32_t seen = s.active;
            int64_t last = now_ms();
            while (now_ms() - last < HOLD_MS && now_ms() - t0 < AWAKE_MAX_MS) {
                vTaskDelay(pdMS_TO_TICKS(250));
                detector_get_stats(&s);
                if (s.active > seen) {
                    seen = s.active;
                    last = now_ms();
                }
            }
            if (events_total(&s) > 0) {
                net_status_t ns;
                net_get_status(&ns);
                net_start();
                wait_alert_done();
                wait_published(ns.published);
            }
        }
    }
    detector_stats_t s;
    detector_get_stats(&s);
    ESP_LOGI(TAG, "awake %lld ms, windows=%lu active=%lu events=%lu floor=%.0f mV, sound cycles=%lu/%lu", now_ms() - t0,
             (unsigned long)s.windows, (unsigned long)s.active, (unsigned long)events_total(&s), s.floor_mv,
             (unsigned long)woke_on_sound, (unsigned long)cycles);
    if (s.active == 0) {
        floor_saved = s.floor_mv;
    }
    detector_stop();
    alert_stop();
    vTaskDelay(pdMS_TO_TICKS(100));
    power_deep_sleep(NIGHT_PERIOD_S, true, true);
}
