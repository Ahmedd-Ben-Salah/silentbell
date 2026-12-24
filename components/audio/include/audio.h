#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#define AUDIO_FS_HZ    8000
#define AUDIO_WIN_N    1024
#define AUDIO_GPIO     1

typedef struct {
    int16_t raw[AUDIO_WIN_N];
    int64_t t_end_us;
    uint32_t seq;
    bool muted;
} audio_window_t;

typedef struct {
    uint64_t samples;
    uint32_t windows;
    uint32_t dropped;
    uint32_t pool_overflows;
    int64_t started_us;
    bool running;
} audio_stats_t;

#define AUDIO_BANDS    8
#define AUDIO_BINS     (AUDIO_WIN_N / 2)

typedef struct {
    float rms_mv;
    float f0_hz;
    float peak_db;
    float tonality;
    float band[AUDIO_BANDS];
    int64_t fft_us;
    bool muted;
} audio_feat_t;

esp_err_t audio_dsp_init(void);
void audio_analyze(const audio_window_t *w, float fs_hz, audio_feat_t *f);
const float *audio_spectrum(void);
float audio_band_lo(int b);
float audio_band_hi(int b);

typedef enum {
    AUDIO_CLS_NONE,
    AUDIO_CLS_FIRE,
    AUDIO_CLS_DOORBELL,
    AUDIO_CLS_BABY,
} audio_cls_t;

typedef struct {
    audio_cls_t cls;
    float f0_hz;
    float score;
    char detail[32];
} audio_event_t;

void audio_cls_reset(int sensitivity);
void audio_cls_set_sensitivity(int sensitivity);
void audio_cls_set_bell_notes(const float *notes_hz, int n);
bool audio_cls_feed(const audio_feat_t *f, audio_event_t *ev);
float audio_cls_noise_floor(void);
void audio_cls_set_floor_start(float mv);
bool audio_cls_last_active(void);
const char *audio_cls_name(audio_cls_t c);

esp_err_t audio_start(void);
esp_err_t audio_stop(void);
bool audio_running(void);
esp_err_t audio_get_window(audio_window_t *out, TickType_t timeout);
void audio_flush(void);
void audio_get_stats(audio_stats_t *out);
void audio_mute_ms(int ms);
int audio_raw_to_mv(int raw);
