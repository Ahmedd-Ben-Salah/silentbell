#include <string.h>
#include "audio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_continuous.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"

#define FRAME_SAMPLES  64
#define FRAME_BYTES    (FRAME_SAMPLES * SOC_ADC_DIGI_RESULT_BYTES)
#define POOL_BYTES     (FRAME_BYTES * 16)
#define QUEUE_LEN      3
#define TASK_STACK     4096
#define TASK_PRIO      10
#define TASK_CORE      1

static const char *TAG = "audio";

static adc_continuous_handle_t adc;
static adc_cali_handle_t cali;
static bool cali_ok;
static QueueHandle_t win_q;
static TaskHandle_t task;
static volatile bool run;
static volatile int64_t mute_until_us;
static audio_stats_t stats;
static portMUX_TYPE stats_mux = portMUX_INITIALIZER_UNLOCKED;
static audio_window_t fill;

static bool IRAM_ATTR on_pool_ovf(adc_continuous_handle_t h, const adc_continuous_evt_data_t *edata, void *user)
{
    stats.pool_overflows++;
    return false;
}

static void push_window(void)
{
    if (xQueueSend(win_q, &fill, 0) != pdTRUE) {
        audio_window_t old;
        xQueueReceive(win_q, &old, 0);
        xQueueSend(win_q, &fill, 0);
        portENTER_CRITICAL(&stats_mux);
        stats.dropped++;
        portEXIT_CRITICAL(&stats_mux);
    }
    portENTER_CRITICAL(&stats_mux);
    stats.windows++;
    portEXIT_CRITICAL(&stats_mux);
}

static void reader_task(void *arg)
{
    static uint8_t buf[FRAME_BYTES];
    static adc_continuous_data_t parsed[FRAME_SAMPLES];
    int pos = 0;
    uint32_t seq = 0;
    bool muted = false;

    while (run) {
        uint32_t got = 0;
        esp_err_t e = adc_continuous_read(adc, buf, sizeof(buf), &got, 100);
        if (e != ESP_OK || got == 0) {
            continue;
        }
        uint32_t n = 0;
        if (adc_continuous_parse_data(adc, buf, got, parsed, &n) != ESP_OK) {
            continue;
        }
        int64_t now = esp_timer_get_time();
        if (now < mute_until_us) {
            muted = true;
        }
        for (uint32_t i = 0; i < n; i++) {
            if (!parsed[i].valid) {
                continue;
            }
            fill.raw[pos++] = (int16_t)parsed[i].raw_data;
            if (pos == AUDIO_WIN_N) {
                fill.t_end_us = now;
                fill.seq = seq++;
                fill.muted = muted || now < mute_until_us;
                push_window();
                pos = 0;
                muted = false;
            }
        }
        portENTER_CRITICAL(&stats_mux);
        stats.samples += n;
        portEXIT_CRITICAL(&stats_mux);
    }
    task = NULL;
    vTaskDelete(NULL);
}

esp_err_t audio_start(void)
{
    if (run) {
        return ESP_OK;
    }
    adc_unit_t unit;
    adc_channel_t ch;
    ESP_ERROR_CHECK(adc_continuous_io_to_channel(AUDIO_GPIO, &unit, &ch));

    adc_continuous_handle_cfg_t hcfg = {
        .max_store_buf_size = POOL_BYTES,
        .conv_frame_size = FRAME_BYTES,
    };
    esp_err_t e = adc_continuous_new_handle(&hcfg, &adc);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "new_handle: %s", esp_err_to_name(e));
        return e;
    }
    adc_digi_pattern_config_t pattern = {
        .atten = ADC_ATTEN_DB_12,
        .channel = ch,
        .unit = unit,
        .bit_width = ADC_BITWIDTH_12,
    };
    adc_continuous_config_t ccfg = {
        .pattern_num = 1,
        .adc_pattern = &pattern,
        .sample_freq_hz = AUDIO_FS_HZ,
        .conv_mode = ADC_CONV_SINGLE_UNIT_1,
        .format = ADC_DIGI_OUTPUT_FORMAT_TYPE2,
    };
    ESP_ERROR_CHECK(adc_continuous_config(adc, &ccfg));
    adc_continuous_evt_cbs_t cbs = {
        .on_pool_ovf = on_pool_ovf,
    };
    ESP_ERROR_CHECK(adc_continuous_register_event_callbacks(adc, &cbs, NULL));

    if (!cali_ok) {
        adc_cali_curve_fitting_config_t kcfg = {
            .unit_id = unit,
            .chan = ch,
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_12,
        };
        cali_ok = adc_cali_create_scheme_curve_fitting(&kcfg, &cali) == ESP_OK;
    }
    if (win_q == NULL) {
        win_q = xQueueCreate(QUEUE_LEN, sizeof(audio_window_t));
    }
    xQueueReset(win_q);
    memset(&stats, 0, sizeof(stats));
    stats.started_us = esp_timer_get_time();
    stats.running = true;
    run = true;
    ESP_ERROR_CHECK(adc_continuous_start(adc));
    xTaskCreatePinnedToCore(reader_task, "audio_in", TASK_STACK, NULL, TASK_PRIO, &task, TASK_CORE);
    ESP_LOGI(TAG, "started: GPIO %d ADC%d ch%d %d Hz, window %d", AUDIO_GPIO, unit + 1, ch, AUDIO_FS_HZ, AUDIO_WIN_N);
    return ESP_OK;
}

esp_err_t audio_stop(void)
{
    if (!run) {
        return ESP_OK;
    }
    run = false;
    while (task != NULL) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    adc_continuous_stop(adc);
    adc_continuous_deinit(adc);
    adc = NULL;
    stats.running = false;
    ESP_LOGI(TAG, "stopped");
    return ESP_OK;
}

bool audio_running(void)
{
    return run;
}

esp_err_t audio_get_window(audio_window_t *out, TickType_t timeout)
{
    if (win_q == NULL || !run) {
        return ESP_ERR_INVALID_STATE;
    }
    return xQueueReceive(win_q, out, timeout) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

void audio_flush(void)
{
    if (win_q != NULL) {
        xQueueReset(win_q);
    }
}

void audio_get_stats(audio_stats_t *out)
{
    portENTER_CRITICAL(&stats_mux);
    *out = stats;
    portEXIT_CRITICAL(&stats_mux);
}

void audio_mute_ms(int ms)
{
    int64_t until = esp_timer_get_time() + (int64_t)ms * 1000;
    if (until > mute_until_us) {
        mute_until_us = until;
    }
}

int audio_raw_to_mv(int raw)
{
    int mv;
    if (cali_ok && adc_cali_raw_to_voltage(cali, raw, &mv) == ESP_OK) {
        return mv;
    }
    return raw * 3100 / 4095;
}
