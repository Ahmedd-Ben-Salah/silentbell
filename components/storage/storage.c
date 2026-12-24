#include <string.h>
#include "esp_littlefs.h"
#include "esp_log.h"
#include "storage.h"

#define SB_PARTITION "storage"

static const char *TAG = "storage";

static const char *class_names[SB_CLASS_N] = { "fire", "doorbell", "baby", "call", "sos" };

const char *sb_class_name(sb_class_t c)
{
    return c < SB_CLASS_N ? class_names[c] : "unknown";
}

int sb_class_from_name(const char *name)
{
    for (int i = 0; i < SB_CLASS_N; i++) {
        if (strcmp(name, class_names[i]) == 0) {
            return i;
        }
    }
    return -1;
}

esp_err_t storage_init(void)
{
    esp_vfs_littlefs_conf_t conf = {
        .base_path = SB_MOUNT_POINT,
        .partition_label = SB_PARTITION,
        .format_if_mount_failed = true,
        .dont_mount = false,
    };
    esp_err_t err = esp_vfs_littlefs_register(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(err));
        return err;
    }
    size_t total = 0, used = 0;
    storage_info(&total, &used);
    ESP_LOGI(TAG, "LittleFS mounted at %s, %u / %u bytes used", SB_MOUNT_POINT, (unsigned)used, (unsigned)total);
    return config_load();
}

esp_err_t storage_info(size_t *total, size_t *used)
{
    return esp_littlefs_info(SB_PARTITION, total, used);
}

esp_err_t storage_format(void)
{
    esp_err_t err = esp_littlefs_format(SB_PARTITION);
    if (err == ESP_OK) {
        err = config_load();
    }
    return err;
}
