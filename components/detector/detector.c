#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "alert.h"
#include "gesture.h"
#include "driver/gpio.h"
#include "audio.h"
#include "detector.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "net.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "storage.h"

#define DET_CORE   1
#define DET_PRIO   8
#define LOG_PRIO   2
#define LOG_Q_LEN  8
#define BTN_GPIO       21
#define BTN_DEBOUNCE   3
#define BTN_LONG_MS    1500
#define LEARN_MS       10000
#define LEARN_MAX_CL   8
#define LEARN_MIN_WIN  3
#define LEARN_ENABLED  0

typedef struct {
    char cls[16];
    char detail[32];
} log_item_t;

static const char *TAG = "detector";
static TaskHandle_t det_task;
static TaskHandle_t log_task;
static QueueHandle_t log_q;
static volatile bool run;
static volatile bool verbose;
static detector_stats_t st;
static audio_window_t win;
static volatile bool learn_req;
static TaskHandle_t btn_task;

typedef struct {
    float f;
    int n;
    float ton;
    float peak;
} cluster_t;

static void say(const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    esp_rom_printf("%s", buf);
}

static sb_class_t to_sb(audio_cls_t c)
{
    switch (c) {
    case AUDIO_CLS_FIRE:
        return SB_CLASS_FIRE;
    case AUDIO_CLS_DOORBELL:
        return SB_CLASS_DOORBELL;
    default:
        return SB_CLASS_BABY;
    }
}

static float fs_now(void)
{
    audio_stats_t a;
    audio_get_stats(&a);
    int64_t dt = esp_timer_get_time() - a.started_us;
    if (dt < 2000000 || a.samples == 0) {
        return 8008.0f;
    }
    return (float)((double)a.samples * 1e6 / (double)dt);
}

static void apply_fingerprint(void)
{
    sb_config_t cfg;
    config_get(&cfg);
    if (cfg.fp_valid[SB_CLASS_DOORBELL]) {
        audio_cls_set_bell_notes(cfg.fp[SB_CLASS_DOORBELL], 4);
        say("detector: doorbell fingerprint %.0f %.0f %.0f %.0f Hz\n", cfg.fp[SB_CLASS_DOORBELL][0],
                 cfg.fp[SB_CLASS_DOORBELL][1], cfg.fp[SB_CLASS_DOORBELL][2], cfg.fp[SB_CLASS_DOORBELL][3]);
    } else {
        audio_cls_set_bell_notes(NULL, 0);
    }
}

static void blink(uint8_t r, uint8_t g, uint8_t b, int times)
{
    for (int i = 0; i < times; i++) {
        alert_show(r, g, b);
        vTaskDelay(pdMS_TO_TICKS(250));
        alert_show(0, 0, 0);
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

static void learn(void)
{
    cluster_t cl[LEARN_MAX_CL] = { 0 };
    int ncl = 0, rings = 0;
    int quiet = 2;
    audio_feat_t f;
    float floor_mv = audio_cls_noise_floor();
    say("DET LEARN start %d s\n", LEARN_MS / 1000);
    alert_show(0, 180, 255);
    audio_flush();
    int64_t end = esp_timer_get_time() + (int64_t)LEARN_MS * 1000;
    while (esp_timer_get_time() < end) {
        if (audio_get_window(&win, pdMS_TO_TICKS(500)) != ESP_OK) {
            continue;
        }
        audio_analyze(&win, fs_now(), &f);
        bool tonal = !f.muted && f.rms_mv > 2.1f * floor_mv && f.tonality >= 0.6f && f.f0_hz >= 400 && f.f0_hz <= 2500;
        if (!f.muted && f.rms_mv <= 2.1f * floor_mv) {
            quiet++;
        }
        if (!tonal) {
            continue;
        }
        if (quiet >= 2) {
            rings++;
        }
        quiet = 0;
        int k = 0;
        while (k < ncl && fabsf(cl[k].f - f.f0_hz) > 0.02f * cl[k].f) {
            k++;
        }
        if (k == ncl) {
            if (ncl == LEARN_MAX_CL) {
                continue;
            }
            cl[ncl++] = (cluster_t){ f.f0_hz, 0, 0, 0 };
        }
        cl[k].f = (cl[k].f * cl[k].n + f.f0_hz) / (cl[k].n + 1);
        cl[k].n++;
        cl[k].ton += f.tonality;
        if (f.rms_mv > cl[k].peak) {
            cl[k].peak = f.rms_mv;
        }
        say("DET LEARN win f0=%.0f rms=%.0f ton=%.2f\n", f.f0_hz, f.rms_mv, f.tonality);
    }
    for (int i = 0; i < ncl; i++) {
        for (int j = i + 1; j < ncl; j++) {
            if (cl[j].n > cl[i].n) {
                cluster_t t = cl[i];
                cl[i] = cl[j];
                cl[j] = t;
            }
        }
    }
    float notes[4] = { 0 };
    int kept = 0, total = 0;
    float ton_sum = 0, peak = 0;
    for (int i = 0; i < ncl && kept < 4; i++) {
        if (cl[i].n < LEARN_MIN_WIN) {
            continue;
        }
        notes[kept++] = cl[i].f;
        total += cl[i].n;
        ton_sum += cl[i].ton;
        if (cl[i].peak > peak) {
            peak = cl[i].peak;
        }
    }
    if (kept == 0 || rings == 0) {
        say("DET LEARN failed notes=%d rings=%d\n", kept, rings);
        blink(255, 0, 0, 3);
        return;
    }
    char json[200], err[64] = "";
    snprintf(json, sizeof(json), "{\"fingerprints\":{\"doorbell\":[%.0f,%.0f,%.0f,%.0f,%d,%.2f,%.0f,0]}}", notes[0],
             notes[1], notes[2], notes[3], rings, ton_sum / total, peak);
    esp_err_t e = config_merge_json(json, err, sizeof(err));
    say("DET LEARN result %s -> %s %s\n", json, esp_err_to_name(e), err);
    if (e != ESP_OK) {
        blink(255, 0, 0, 3);
        return;
    }
    apply_fingerprint();
    history_append("learn", "doorbell");
    blink(0, 255, 0, 3);
}

static void button(void *arg)
{
    gpio_config_t c = {
        .pin_bit_mask = 1ULL << BTN_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&c);
    int stable = 1, same = 0, last = 1;
    int64_t down_at = 0;
    bool long_sent = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10));
        int raw = gpio_get_level(BTN_GPIO);
        same = raw == last ? same + 1 : 0;
        last = raw;
        if (same >= BTN_DEBOUNCE && raw != stable) {
            stable = raw;
            if (stable == 0) {
                down_at = esp_timer_get_time();
                long_sent = false;
            } else if (!long_sent) {
                alert_stop();
                say("DET BTN short: alert stopped\n");
            }
        }
        if (stable == 0 && !long_sent &&
            esp_timer_get_time() - down_at >= (int64_t)BTN_LONG_MS * 1000) {
            long_sent = true;
            if (LEARN_ENABLED) {
                learn_req = true;
                say("DET BTN long: learning mode\n");
            } else {
                alert_stop();
                gesture_request_camera();
                say("DET BTN long: camera gesture\n");
            }
        }
    }
}

static void logger(void *arg)
{
    log_item_t it;
    for (;;) {
        if (xQueueReceive(log_q, &it, portMAX_DELAY) == pdTRUE) {
            int64_t t0 = esp_timer_get_time();
            history_append(it.cls, it.detail);
            net_publish_event(it.cls, it.detail, NULL);
            say("detector: history %s;%s (%lld ms)\n", it.cls, it.detail, (esp_timer_get_time() - t0) / 1000);
        }
    }
}

static void detect(void *arg)
{
    sb_config_t cfg;
    config_get(&cfg);
    audio_cls_reset(cfg.sensitivity);
    audio_feat_t f;
    audio_event_t ev;
    apply_fingerprint();
    audio_flush();
    while (run) {
        if (learn_req) {
            learn_req = false;
            alert_stop();
            learn();
            audio_cls_reset(cfg.sensitivity);
            audio_flush();
            continue;
        }
        if (audio_get_window(&win, pdMS_TO_TICKS(500)) != ESP_OK) {
            continue;
        }
        int64_t t0 = esp_timer_get_time();
        audio_analyze(&win, fs_now(), &f);
        bool hit = audio_cls_feed(&f, &ev);
        int64_t dt = esp_timer_get_time() - t0;
        if (dt > st.worst_us) {
            st.worst_us = dt;
        }
        st.windows++;
        st.floor_mv = audio_cls_noise_floor();
        if (audio_cls_last_active()) {
            st.active++;
        }
        if (verbose) {
            say("DET %c rms=%.0f f0=%.0f ton=%.2f muted=%d\n", audio_cls_last_active() ? 'a' : 'q', f.rms_mv, f.f0_hz, f.tonality, f.muted);
        }
        if (!hit) {
            continue;
        }
        sb_class_t sc = to_sb(ev.cls);
        alert_trigger(sc);
        st.events[sc]++;
        log_item_t it;
        snprintf(it.cls, sizeof(it.cls), "%s", sb_class_name(sc));
        snprintf(it.detail, sizeof(it.detail), "%s", ev.detail);
        if (xQueueSend(log_q, &it, 0) != pdTRUE) {
            st.log_drops++;
        }
        say("DET EVENT class=%s detail=%s t=%lld ms\n", it.cls, it.detail, esp_timer_get_time() / 1000);
    }
    det_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t detector_start(void)
{
    if (run) {
        return ESP_OK;
    }
    audio_dsp_init();
    alert_init();
    esp_err_t e = audio_start();
    if (e != ESP_OK) {
        return e;
    }
    if (log_q == NULL) {
        log_q = xQueueCreate(LOG_Q_LEN, sizeof(log_item_t));
        xTaskCreatePinnedToCore(logger, "hist_log", 4096, NULL, LOG_PRIO, &log_task, 0);
    }
    if (btn_task == NULL) {
        xTaskCreatePinnedToCore(button, "button", 3072, NULL, 5, &btn_task, 0);
    }
    memset(&st, 0, sizeof(st));
    st.running = true;
    run = true;
    xTaskCreatePinnedToCore(detect, "detector", 4096, NULL, DET_PRIO, &det_task, DET_CORE);
    ESP_LOGI(TAG, "started on core %d", DET_CORE);
    return ESP_OK;
}

esp_err_t detector_stop(void)
{
    if (!run) {
        return ESP_OK;
    }
    run = false;
    while (det_task != NULL) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    st.running = false;
    alert_stop();
    return ESP_OK;
}

void detector_get_stats(detector_stats_t *out)
{
    *out = st;
}

void detector_set_verbose(bool on)
{
    verbose = on;
}
