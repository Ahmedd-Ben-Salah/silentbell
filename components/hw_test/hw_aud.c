#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "audio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"
#include "storage.h"

static audio_window_t win;

static void print_rate(int sec)
{
    audio_stats_t a, b;
    audio_get_stats(&a);
    int64_t t0 = esp_timer_get_time();
    vTaskDelay(pdMS_TO_TICKS(sec * 1000));
    audio_get_stats(&b);
    int64_t dt = esp_timer_get_time() - t0;
    double fs = (double)(b.samples - a.samples) * 1e6 / (double)dt;
    printf("AUD rate samples=%llu over %lld us -> fs=%.1f Hz (target %d) windows=%lu dropped=%lu pool_ovf=%lu\n",
           (unsigned long long)(b.samples - a.samples), (long long)dt, fs, AUDIO_FS_HZ,
           (unsigned long)(b.windows - a.windows), (unsigned long)(b.dropped - a.dropped),
           (unsigned long)(b.pool_overflows - a.pool_overflows));
}

static void print_windows(int n)
{
    audio_flush();
    int64_t prev = 0;
    for (int w = 0; w < n; w++) {
        if (audio_get_window(&win, pdMS_TO_TICKS(1000)) != ESP_OK) {
            printf("AUD window timeout\n");
            return;
        }
        double sum = 0;
        int mn = 4095, mx = 0;
        for (int i = 0; i < AUDIO_WIN_N; i++) {
            sum += win.raw[i];
            if (win.raw[i] < mn) {
                mn = win.raw[i];
            }
            if (win.raw[i] > mx) {
                mx = win.raw[i];
            }
        }
        double mean = sum / AUDIO_WIN_N;
        double acc = 0;
        for (int i = 0; i < AUDIO_WIN_N; i++) {
            double d = win.raw[i] - mean;
            acc += d * d;
        }
        double rms_raw = sqrt(acc / AUDIO_WIN_N);
        int mean_mv = audio_raw_to_mv((int)mean);
        int rms_mv = audio_raw_to_mv((int)(mean + rms_raw)) - mean_mv;
        printf("AUD win seq=%lu dt=%lld ms mean=%d mV rms=%d mV min=%d mV max=%d mV muted=%d\n",
               (unsigned long)win.seq, (long long)(prev ? (win.t_end_us - prev) / 1000 : 0), mean_mv, rms_mv,
               audio_raw_to_mv(mn), audio_raw_to_mv(mx), win.muted);
        prev = win.t_end_us;
    }
}

static float measured_fs(void)
{
    audio_stats_t st;
    audio_get_stats(&st);
    int64_t dt = esp_timer_get_time() - st.started_us;
    if (dt < 2000000 || st.samples == 0) {
        return 8008.0f;
    }
    return (float)((double)st.samples * 1e6 / (double)dt);
}

static void print_fft(int n)
{
    audio_feat_t f;
    float fs = measured_fs();
    printf("AUD fft fs=%.1f Hz bin=%.2f Hz bands:", fs, fs / AUDIO_WIN_N);
    for (int b = 0; b < AUDIO_BANDS; b++) {
        printf(" %d-%d", (int)audio_band_lo(b), (int)audio_band_hi(b));
    }
    printf("\n");
    audio_flush();
    for (int w = 0; w < n; w++) {
        if (audio_get_window(&win, pdMS_TO_TICKS(1000)) != ESP_OK) {
            printf("AUD window timeout\n");
            return;
        }
        audio_analyze(&win, fs, &f);
        printf("AUD f seq=%lu rms=%.0f f0=%.0f ton=%.2f bands=", (unsigned long)win.seq, f.rms_mv, f.f0_hz,
               f.tonality);
        for (int b = 0; b < AUDIO_BANDS; b++) {
            printf("%.2f%s", f.band[b], b < AUDIO_BANDS - 1 ? "," : "");
        }
        printf(" fft=%lld us muted=%d\n", (long long)f.fft_us, f.muted);
    }
}

static void dump_window(void)
{
    audio_feat_t f;
    float fs = measured_fs();
    audio_flush();
    if (audio_get_window(&win, pdMS_TO_TICKS(1000)) != ESP_OK) {
        printf("AUD window timeout\n");
        return;
    }
    audio_analyze(&win, fs, &f);
    printf("AUD DUMP fs=%.2f n=%d f0=%.1f rms=%.1f ton=%.3f\n", fs, AUDIO_WIN_N, f.f0_hz, f.rms_mv, f.tonality);
    for (int i = 0; i < AUDIO_WIN_N; i += 16) {
        printf("AUD RAW");
        for (int j = i; j < i + 16; j++) {
            printf(" %d", win.raw[j]);
        }
        printf("\n");
    }
    const float *m = audio_spectrum();
    for (int k = 0; k < AUDIO_BINS; k += 8) {
        printf("AUD MAG");
        for (int j = k; j < k + 8; j++) {
            printf(" %.4g", m[j]);
        }
        printf("\n");
    }
    printf("AUD DUMP END\n");
}

static void live(int sec)
{
    sb_config_t cfg;
    config_get(&cfg);
    audio_cls_reset(cfg.sensitivity);
    float fs = measured_fs();
    audio_feat_t f;
    audio_event_t ev;
    int events[4] = { 0 };
    int n = (int)(sec * fs / AUDIO_WIN_N);
    printf("AUD live %d s (%d windows) sensitivity=%d fs=%.1f\n", sec, n, cfg.sensitivity, fs);
    audio_flush();
    for (int w = 0; w < n; w++) {
        if (audio_get_window(&win, pdMS_TO_TICKS(1000)) != ESP_OK) {
            printf("AUD window timeout\n");
            return;
        }
        audio_analyze(&win, fs, &f);
        bool hit = audio_cls_feed(&f, &ev);
        if (audio_cls_last_active()) {
            printf("AUD a t=%.2f rms=%.0f f0=%.0f ton=%.2f floor=%.0f\n", w * AUDIO_WIN_N / fs, f.rms_mv, f.f0_hz,
                   f.tonality, audio_cls_noise_floor());
        }
        if (hit) {
            events[ev.cls]++;
            printf("AUD EVENT t=%.2f class=%s detail=%s\n", w * AUDIO_WIN_N / fs, audio_cls_name(ev.cls), ev.detail);
        }
    }
    printf("AUD live done fire=%d doorbell=%d baby=%d floor=%.0f mV\n", events[AUDIO_CLS_FIRE],
           events[AUDIO_CLS_DOORBELL], events[AUDIO_CLS_BABY], audio_cls_noise_floor());
}

int hw_aud_cmd(int argc, char **argv)
{
    const char *sub = argc > 1 ? argv[1] : "stat";
    int arg = argc > 2 ? atoi(argv[2]) : 0;
    if (strcmp(sub, "stop") == 0) {
        audio_stop();
        printf("AUD stopped\n");
        return 0;
    }
    if (audio_start() != ESP_OK) {
        printf("AUD start failed\n");
        return 1;
    }
    if (strcmp(sub, "start") == 0) {
        printf("AUD running\n");
    } else if (strcmp(sub, "rate") == 0) {
        print_rate(arg > 0 && arg <= 30 ? arg : 5);
    } else if (strcmp(sub, "fft") == 0) {
        audio_dsp_init();
        print_fft(arg > 0 && arg <= 200 ? arg : 8);
    } else if (strcmp(sub, "live") == 0) {
        audio_dsp_init();
        live(arg > 0 && arg <= 120 ? arg : 10);
    } else if (strcmp(sub, "dump") == 0) {
        audio_dsp_init();
        dump_window();
    } else if (strcmp(sub, "mute") == 0) {
        audio_mute_ms(arg > 0 ? arg : 500);
        print_windows(6);
    } else {
        print_windows(arg > 0 && arg <= 100 ? arg : 8);
    }
    return 0;
}
