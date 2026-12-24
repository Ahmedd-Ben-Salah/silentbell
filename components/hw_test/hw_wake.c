#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"

#define WAKE_MAX_PRINT  40

static void wake_volt(int wake_gpio)
{
    adc_unit_t unit;
    adc_channel_t ch;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(wake_gpio, &unit, &ch));
    adc_oneshot_unit_handle_t h;
    adc_oneshot_unit_init_cfg_t ucfg = {
        .unit_id = unit,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&ucfg, &h));
    adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(h, ch, &ccfg));
    adc_cali_handle_t cali = NULL;
    adc_cali_curve_fitting_config_t kcfg = {
        .unit_id = unit,
        .chan = ch,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    bool cal = adc_cali_create_scheme_curve_fitting(&kcfg, &cali) == ESP_OK;
    int raw, mv, vmin = 9999, vmax = 0;
    long sum = 0;
    for (int i = 0; i < 200; i++) {
        ESP_ERROR_CHECK(adc_oneshot_read(h, ch, &raw));
        mv = cal ? 0 : raw * 3100 / 4095;
        if (cal) {
            adc_cali_raw_to_voltage(cali, raw, &mv);
        }
        sum += mv;
        if (mv < vmin) {
            vmin = mv;
        }
        if (mv > vmax) {
            vmax = mv;
        }
        esp_rom_delay_us(500);
    }
    printf("WAKE volt gpio=%d ADC%d ch%d mean=%ld mV min=%d mV max=%d mV\n", wake_gpio, unit + 1, ch, sum / 200, vmin, vmax);
    if (cal) {
        adc_cali_delete_scheme_curve_fitting(cali);
    }
    ESP_ERROR_CHECK(adc_oneshot_del_unit(h));
    ESP_ERROR_CHECK(gpio_reset_pin((gpio_num_t)wake_gpio));
}

int hw_wake_cmd(int argc, char **argv)
{
    int sec = 10;
    bool pu = true;
    bool volt = false;
    int wake_gpio = 19;
    for (int a = 1; a < argc; a++) {
        if (argv[a][0] == 'g') {
            wake_gpio = atoi(argv[a] + 1);
        } else if (strcmp(argv[a], "volt") == 0) {
            volt = true;
        } else if (strcmp(argv[a], "pu") == 0) {
            pu = true;
        } else if (strcmp(argv[a], "nopu") == 0) {
            pu = false;
        } else {
            sec = atoi(argv[a]);
        }
    }
    if (sec <= 0 || sec > 60) {
        sec = 10;
    }
    if (wake_gpio != 14 && wake_gpio != 42 && wake_gpio != 3 && wake_gpio != 19) {
        printf("WAKE refused gpio=%d, allowed: 3 14 19 42\n", wake_gpio);
        return 1;
    }
    if (volt) {
        if (wake_gpio == 42) {
            printf("WAKE volt refused: GPIO 42 has no ADC\n");
            return 1;
        }
        wake_volt(wake_gpio);
        return 0;
    }
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << wake_gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = pu ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));

    int level = gpio_get_level((gpio_num_t)wake_gpio);
    printf("WAKE gpio=%d listen=%d s pullup=%d initial_level=%d\n", wake_gpio, sec, pu, level);
    int64_t t0 = esp_timer_get_time();
    int64_t end = t0 + (int64_t)sec * 1000000;
    int64_t low_since = level == 0 ? t0 : -1;
    int64_t low_total = 0;
    int edges = 0;
    int bursts = 0;
    int64_t last_edge = -1000000;
    int64_t burst_start = 0;
    int burst_edges = 0;
    int spin = 0;
    while (esp_timer_get_time() < end) {
        esp_rom_delay_us(100);
        if (++spin >= 80) {
            spin = 0;
            vTaskDelay(1);
        }
        int64_t t = esp_timer_get_time();
        if (burst_edges > 0 && t - last_edge > 200000) {
            if (bursts <= WAKE_MAX_PRINT) {
                printf("WAKE event %d t=%lld ms duration=%lld ms edges=%d\n", bursts, (long long)((burst_start - t0) / 1000),
                       (long long)((last_edge - burst_start) / 1000), burst_edges);
            }
            burst_edges = 0;
        }
        int now_level = gpio_get_level((gpio_num_t)wake_gpio);
        if (now_level != level) {
            edges++;
            if (burst_edges == 0) {
                bursts++;
                burst_start = t;
            }
            burst_edges++;
            last_edge = t;
            if (now_level == 0) {
                low_since = t;
            } else if (low_since >= 0) {
                low_total += t - low_since;
                low_since = -1;
            }
            level = now_level;
        }
    }
    if (burst_edges > 0 && bursts <= WAKE_MAX_PRINT) {
        printf("WAKE event %d t=%lld ms duration=%lld ms edges=%d\n", bursts, (long long)((burst_start - t0) / 1000),
               (long long)((last_edge - burst_start) / 1000), burst_edges);
    }
    if (low_since >= 0) {
        low_total += end - low_since;
    }
    printf("WAKE edges=%d events=%d low_time=%lld ms final_level=%d\n", edges, bursts,
           (long long)(low_total / 1000), level);
    printf("WAKE test done\n");
    return 0;
}
