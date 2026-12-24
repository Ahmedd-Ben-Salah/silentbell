#include "detector.h"
#include <stdio.h>
#include "esp_log.h"
#include "esp_system.h"
#include "gesture.h"
#include "hw_test.h"
#include "net.h"
#include "night.h"
#include "power.h"
#include "storage.h"

static void on_sign(const char *name)
{
    gesture_request(name);
}

void app_main(void)
{
    power_boot();
    hw_outputs_off();
    if (storage_init() == ESP_OK) {
        char why[16];
        if (!power_woke_from_deep_sleep()) {
            snprintf(why, sizeof(why), "reset=%d", (int)esp_reset_reason());
            history_append("boot", why);
        }
    } else {
        ESP_LOGE("main", "storage unavailable");
    }
    sb_config_t cfg;
    config_get(&cfg);
    hw_test_start();
    if (cfg.energy == SB_ENERGY_NIGHT) {
        night_run();
        return;
    }
    power_normal_mode();
    gesture_start();
    net_set_sign_handler(on_sign);
    net_start();
    if (detector_start() != ESP_OK) {
        ESP_LOGE("main", "detector not started");
    }
}
