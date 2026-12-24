#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/rtc_io.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_timer.h"
#include "audio.h"
#include "hw_test.h"

#define MIC_ATTEN      ADC_ATTEN_DB_12
#define MIC_BITS       ADC_BITWIDTH_12
#define MIC_FS_HZ      8000
#define MIC_PERIOD_US  (1000000 / MIC_FS_HZ)
#define MIC_MAX_MS     1000
#define MIC_MAX_N      (MIC_FS_HZ * MIC_MAX_MS / 1000)
#define MIC_FULL_MV    3100

static adc_oneshot_unit_handle_t mic_unit;
static adc_cali_handle_t mic_cali;
static adc_channel_t mic_ch;
static adc_unit_t mic_unit_id;
static int mic_gpio = -1;
static bool mic_ready;
static bool mic_calibrated;
static int16_t mic_buf[MIC_MAX_N];

static void mic_init(int gpio)
{
    if (mic_ready && gpio == mic_gpio) {
        return;
    }
    adc_unit_t unit;
    adc_channel_t ch;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(gpio, &unit, &ch));
    printf("MIC gpio=%d -> ADC%d channel %d\n", gpio, unit + 1, ch);
    if (unit != ADC_UNIT_1) {
        printf("MIC refused: only ADC1 works with Wi-Fi\n");
        return;
    }
    if (!mic_ready) {
        adc_oneshot_unit_init_cfg_t ucfg = {
            .unit_id = unit,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };
        ESP_ERROR_CHECK(adc_oneshot_new_unit(&ucfg, &mic_unit));
        mic_unit_id = unit;
    }
    adc_oneshot_chan_cfg_t ccfg = {
        .atten = MIC_ATTEN,
        .bitwidth = MIC_BITS,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(mic_unit, ch, &ccfg));
    if (mic_calibrated) {
        ESP_ERROR_CHECK(adc_cali_delete_scheme_curve_fitting(mic_cali));
        mic_calibrated = false;
    }
    adc_cali_curve_fitting_config_t kcfg = {
        .unit_id = mic_unit_id,
        .chan = ch,
        .atten = MIC_ATTEN,
        .bitwidth = MIC_BITS,
    };
    mic_calibrated = adc_cali_create_scheme_curve_fitting(&kcfg, &mic_cali) == ESP_OK;
    printf("MIC calibration=%s\n", mic_calibrated ? "curve_fitting" : "none (linear estimate)");
    mic_ch = ch;
    mic_gpio = gpio;
    mic_ready = true;
}

static int mic_to_mv(int raw)
{
    int mv;
    if (mic_calibrated && adc_cali_raw_to_voltage(mic_cali, raw, &mv) == ESP_OK) {
        return mv;
    }
    return raw * MIC_FULL_MV / 4095;
}

int hw_mic_cmd(int argc, char **argv)
{
    if (audio_running()) {
        printf("MIC refused: continuous audio is running, use 'aud stop' first\n");
        return 1;
    }
    int ms = 500;
    int gpio = 1;
    const char *pull = "none";
    for (int a = 1; a < argc; a++) {
        if (argv[a][0] == 'g') {
            gpio = atoi(argv[a] + 1);
        } else if (strcmp(argv[a], "pu") == 0 || strcmp(argv[a], "pd") == 0) {
            pull = argv[a];
        } else {
            ms = atoi(argv[a]);
        }
    }
    if (ms <= 0 || ms > MIC_MAX_MS) {
        ms = 500;
    }
    if (gpio != 1 && gpio != 2 && gpio != 3) {
        printf("MIC refused gpio=%d, allowed: 1 2 3\n", gpio);
        return 1;
    }
    int n = MIC_FS_HZ * ms / 1000;
    mic_init(gpio);
    if (!mic_ready || mic_gpio != gpio) {
        return 1;
    }
    rtc_gpio_pullup_dis((gpio_num_t)gpio);
    rtc_gpio_pulldown_dis((gpio_num_t)gpio);
    if (strcmp(pull, "pu") == 0) {
        rtc_gpio_pullup_en((gpio_num_t)gpio);
    } else if (strcmp(pull, "pd") == 0) {
        rtc_gpio_pulldown_en((gpio_num_t)gpio);
    }
    printf("MIC pull=%s\n", pull);

    int late = 0;
    int raw;
    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < n; i++) {
        int64_t due = t0 + (int64_t)i * MIC_PERIOD_US;
        int64_t now = esp_timer_get_time();
        if (now > due + MIC_PERIOD_US / 2) {
            late++;
        }
        while (now < due) {
            now = esp_timer_get_time();
        }
        ESP_ERROR_CHECK(adc_oneshot_read(mic_unit, mic_ch, &raw));
        mic_buf[i] = (int16_t)raw;
    }
    int64_t dt = esp_timer_get_time() - t0;

    int rmin = 4095, rmax = 0;
    double sum = 0;
    for (int i = 0; i < n; i++) {
        int mv = mic_to_mv(mic_buf[i]);
        mic_buf[i] = (int16_t)mv;
        if (mv < rmin) {
            rmin = mv;
        }
        if (mv > rmax) {
            rmax = mv;
        }
        sum += mv;
    }
    double mean = sum / n;
    double acc = 0;
    for (int i = 0; i < n; i++) {
        double d = mic_buf[i] - mean;
        acc += d * d;
    }
    double rms = sqrt(acc / n);

    printf("MIC n=%d duration=%lld us fs_real=%.1f Hz late=%d\n", n, (long long)dt, n * 1e6 / (double)dt, late);
    printf("MIC min=%d mV max=%d mV vpp=%d mV mean=%.1f mV rms_ac=%.1f mV\n", rmin, rmax, rmax - rmin, mean, rms);
    int hist[8] = { 0 };
    for (int i = 0; i < n; i++) {
        int b = mic_buf[i] * 8 / (MIC_FULL_MV + 1);
        if (b < 0) {
            b = 0;
        }
        if (b > 7) {
            b = 7;
        }
        hist[b]++;
    }
    printf("MIC hist_400mV_bins=");
    for (int b = 0; b < 8; b++) {
        printf("%d%s", hist[b] * 100 / n, b < 7 ? "," : "%\n");
    }
    int cross = 0;
    int first = -1, last = -1;
    for (int i = 1; i < n; i++) {
        if (mic_buf[i - 1] < mean && mic_buf[i] >= mean) {
            if (first < 0) {
                first = i;
            }
            last = i;
            cross++;
        }
    }
    if (cross > 1) {
        printf("MIC dominant_freq=%.1f Hz\n", (cross - 1) * (double)MIC_FS_HZ / (last - first));
    }
    printf("MIC first32=");
    for (int i = 0; i < 32 && i < n; i++) {
        printf("%d%s", mic_buf[i], i < 31 ? " " : "\n");
    }
    rtc_gpio_pullup_dis((gpio_num_t)gpio);
    rtc_gpio_pulldown_dis((gpio_num_t)gpio);
    printf("MIC test done\n");
    return 0;
}
