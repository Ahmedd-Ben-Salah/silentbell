#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#define SB_MOUNT_POINT   "/data"
#define SB_CONFIG_PATH   SB_MOUNT_POINT "/config.json"
#define SB_HISTORY_PATH  SB_MOUNT_POINT "/history.csv"
#define SB_FP_BANDS      8

typedef enum {
    SB_CLASS_FIRE,
    SB_CLASS_DOORBELL,
    SB_CLASS_BABY,
    SB_CLASS_CALL,
    SB_CLASS_SOS,
    SB_CLASS_N,
} sb_class_t;

typedef enum {
    SB_ENERGY_NORMAL,
    SB_ENERGY_NIGHT,
} sb_energy_t;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t vib;
} sb_alert_t;

typedef struct {
    char device_id[33];
    char wifi_ssid[33];
    char wifi_pass[65];
    char mqtt_uri[128];
    char mqtt_user[33];
    char mqtt_pass[65];
    sb_alert_t alert[SB_CLASS_N];
    int sensitivity;
    sb_energy_t energy;
    bool fp_valid[SB_CLASS_N];
    float fp[SB_CLASS_N][SB_FP_BANDS];
} sb_config_t;

esp_err_t storage_init(void);
esp_err_t storage_info(size_t *total, size_t *used);
esp_err_t storage_format(void);

const char *sb_class_name(sb_class_t c);
int sb_class_from_name(const char *name);

esp_err_t config_load(void);
void config_get(sb_config_t *out);
esp_err_t config_save(void);
esp_err_t config_reset(void);
esp_err_t config_merge_json(const char *json, char *err, size_t err_len);
esp_err_t config_set_path(const char *path, const char *value, char *err, size_t err_len);
char *config_to_json(bool hide_secrets);

esp_err_t history_append(const char *cls, const char *detail);
int history_read_last(int n, char *buf, size_t len);
esp_err_t history_clear(void);
size_t history_size(void);
