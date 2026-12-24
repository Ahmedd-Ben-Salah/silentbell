#include <stdio.h>
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "power.h"

static const char *TAG = "power";
static const int led_pins[] = { 38, 47, 2 };

void power_boot(void)
{
    gpio_hold_dis(POWER_MOTOR_GPIO);
    for (size_t i = 0; i < sizeof(led_pins) / sizeof(led_pins[0]); i++) {
        gpio_hold_dis(led_pins[i]);
    }
    gpio_deep_sleep_hold_dis();
    rtc_gpio_deinit(POWER_WAKE_GPIO);
    rtc_gpio_deinit(POWER_BUTTON_GPIO);
    ESP_LOGI(TAG, "wake cause: %s", power_wake_cause());
}

const char *power_wake_cause(void)
{
    switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_TIMER:
        return "timer";
    case ESP_SLEEP_WAKEUP_EXT0:
        return "sound";
    case ESP_SLEEP_WAKEUP_EXT1:
        return "button";
    case ESP_SLEEP_WAKEUP_UNDEFINED:
        return "power-on";
    default:
        return "other";
    }
}

bool power_woke_from_deep_sleep(void)
{
    esp_sleep_wakeup_cause_t c = esp_sleep_get_wakeup_cause();
    return c == ESP_SLEEP_WAKEUP_TIMER || c == ESP_SLEEP_WAKEUP_EXT0 || c == ESP_SLEEP_WAKEUP_EXT1;
}

bool power_woke_by_button(void)
{
    return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1;
}

static void park_output(int pin)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 0);
    gpio_hold_en(pin);
}

void power_deep_sleep(uint32_t timer_s, bool sound_wake, bool button_wake)
{
    park_output(POWER_MOTOR_GPIO);
    for (size_t i = 0; i < sizeof(led_pins) / sizeof(led_pins[0]); i++) {
        park_output(led_pins[i]);
    }
    gpio_deep_sleep_hold_en();
    if (timer_s > 0) {
        esp_sleep_enable_timer_wakeup((uint64_t)timer_s * 1000000ULL);
    }
    if (sound_wake) {
        gpio_config_t in = {
            .pin_bit_mask = 1ULL << POWER_WAKE_GPIO,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
        };
        gpio_config(&in);
        rtc_gpio_init(POWER_WAKE_GPIO);
        rtc_gpio_set_direction(POWER_WAKE_GPIO, RTC_GPIO_MODE_INPUT_ONLY);
        rtc_gpio_pullup_en(POWER_WAKE_GPIO);
        rtc_gpio_pulldown_dis(POWER_WAKE_GPIO);
        esp_sleep_enable_ext0_wakeup(POWER_WAKE_GPIO, 0);
    }
    if (sound_wake || button_wake) {
        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    }
    if (button_wake) {
        rtc_gpio_init(POWER_BUTTON_GPIO);
        rtc_gpio_set_direction(POWER_BUTTON_GPIO, RTC_GPIO_MODE_INPUT_ONLY);
        rtc_gpio_pullup_en(POWER_BUTTON_GPIO);
        rtc_gpio_pulldown_dis(POWER_BUTTON_GPIO);
        esp_sleep_enable_ext1_wakeup_io(1ULL << POWER_BUTTON_GPIO, ESP_EXT1_WAKEUP_ANY_LOW);
    }
    ESP_LOGI(TAG, "deep sleep: timer=%lus sound=%d button=%d", (unsigned long)timer_s, sound_wake, button_wake);
    fflush(stdout);
    esp_deep_sleep_start();
}

esp_err_t power_normal_mode(void)
{
    esp_pm_config_t pm = {
        .max_freq_mhz = 160,
        .min_freq_mhz = 80,
        .light_sleep_enable = true,
    };
    esp_err_t e = esp_pm_configure(&pm);
    ESP_LOGI(TAG, "normal mode: DFS 160/80 MHz, auto light sleep when idle: %s", esp_err_to_name(e));
    return e;
}

void power_dump(void)
{
    esp_pm_dump_locks(stdout);
}
