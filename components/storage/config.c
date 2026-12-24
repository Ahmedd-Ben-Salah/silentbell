#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "storage.h"

#define SB_CONFIG_TMP     SB_MOUNT_POINT "/config.tmp"
#define SB_CONFIG_MAX_LEN 4096

static const char *TAG = "config";
static sb_config_t cfg;
static SemaphoreHandle_t cfg_lock;

static void lock(void)
{
    if (cfg_lock == NULL) {
        cfg_lock = xSemaphoreCreateMutex();
    }
    xSemaphoreTake(cfg_lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(cfg_lock);
}

static void set_defaults(sb_config_t *c)
{
    memset(c, 0, sizeof(*c));
    strcpy(c->device_id, "silentbell-01");
    c->alert[SB_CLASS_FIRE] = (sb_alert_t){ 255, 0, 0, 255 };
    c->alert[SB_CLASS_DOORBELL] = (sb_alert_t){ 255, 70, 0, 128 };
    c->alert[SB_CLASS_BABY] = (sb_alert_t){ 180, 0, 255, 200 };
    c->alert[SB_CLASS_CALL] = (sb_alert_t){ 0, 0, 255, 255 };
    c->alert[SB_CLASS_SOS] = (sb_alert_t){ 255, 0, 0, 255 };
    c->sensitivity = 60;
    c->energy = SB_ENERGY_NORMAL;
}

static void put_err(char *err, size_t len, const char *fmt, const char *key)
{
    if (err != NULL && len > 0) {
        snprintf(err, len, fmt, key);
    }
}

static esp_err_t take_string(const cJSON *item, char *dst, size_t size, const char *key, char *err, size_t len)
{
    if (!cJSON_IsString(item)) {
        put_err(err, len, "%s must be a string", key);
        return ESP_ERR_INVALID_ARG;
    }
    if (strlen(item->valuestring) >= size) {
        put_err(err, len, "%s is too long", key);
        return ESP_ERR_INVALID_SIZE;
    }
    strcpy(dst, item->valuestring);
    return ESP_OK;
}

static esp_err_t take_int(const cJSON *item, int lo, int hi, int *dst, const char *key, char *err, size_t len)
{
    if (!cJSON_IsNumber(item)) {
        put_err(err, len, "%s must be a number", key);
        return ESP_ERR_INVALID_ARG;
    }
    double v = cJSON_GetNumberValue(item);
    if (v < lo || v > hi) {
        put_err(err, len, "%s is out of range", key);
        return ESP_ERR_INVALID_ARG;
    }
    *dst = (int)v;
    return ESP_OK;
}

static esp_err_t merge_section(const cJSON *obj, const char *const *keys, char *const *dsts, const size_t *sizes, int n,
                               const char *section, char *err, size_t len)
{
    if (!cJSON_IsObject(obj)) {
        put_err(err, len, "%s must be an object", section);
        return ESP_ERR_INVALID_ARG;
    }
    const cJSON *it;
    cJSON_ArrayForEach(it, obj)
    {
        int k = 0;
        while (k < n && strcmp(it->string, keys[k]) != 0) {
            k++;
        }
        if (k == n) {
            put_err(err, len, "unknown key %s", it->string);
            return ESP_ERR_NOT_FOUND;
        }
        esp_err_t e = take_string(it, dsts[k], sizes[k], it->string, err, len);
        if (e != ESP_OK) {
            return e;
        }
    }
    return ESP_OK;
}

static esp_err_t merge_alerts(const cJSON *obj, sb_config_t *c, char *err, size_t len)
{
    if (!cJSON_IsObject(obj)) {
        put_err(err, len, "%s must be an object", "alerts");
        return ESP_ERR_INVALID_ARG;
    }
    const cJSON *cls;
    cJSON_ArrayForEach(cls, obj)
    {
        int idx = sb_class_from_name(cls->string);
        if (idx < 0 || !cJSON_IsObject(cls)) {
            put_err(err, len, "unknown alert class %s", cls->string);
            return ESP_ERR_NOT_FOUND;
        }
        const cJSON *f;
        cJSON_ArrayForEach(f, cls)
        {
            int v;
            esp_err_t e = take_int(f, 0, 255, &v, f->string, err, len);
            if (e != ESP_OK) {
                return e;
            }
            if (strcmp(f->string, "r") == 0) {
                c->alert[idx].r = v;
            } else if (strcmp(f->string, "g") == 0) {
                c->alert[idx].g = v;
            } else if (strcmp(f->string, "b") == 0) {
                c->alert[idx].b = v;
            } else if (strcmp(f->string, "vib") == 0) {
                c->alert[idx].vib = v;
            } else {
                put_err(err, len, "unknown alert field %s", f->string);
                return ESP_ERR_NOT_FOUND;
            }
        }
    }
    return ESP_OK;
}

static esp_err_t merge_fingerprints(const cJSON *obj, sb_config_t *c, char *err, size_t len)
{
    if (!cJSON_IsObject(obj)) {
        put_err(err, len, "%s must be an object", "fingerprints");
        return ESP_ERR_INVALID_ARG;
    }
    const cJSON *cls;
    cJSON_ArrayForEach(cls, obj)
    {
        int idx = sb_class_from_name(cls->string);
        if (idx < 0) {
            put_err(err, len, "unknown fingerprint class %s", cls->string);
            return ESP_ERR_NOT_FOUND;
        }
        if (cJSON_IsNull(cls)) {
            c->fp_valid[idx] = false;
            continue;
        }
        if (!cJSON_IsArray(cls) || cJSON_GetArraySize(cls) != SB_FP_BANDS) {
            put_err(err, len, "fingerprint %s must be an array of 8 numbers", cls->string);
            return ESP_ERR_INVALID_ARG;
        }
        for (int b = 0; b < SB_FP_BANDS; b++) {
            const cJSON *v = cJSON_GetArrayItem(cls, b);
            if (!cJSON_IsNumber(v)) {
                put_err(err, len, "fingerprint %s must contain numbers", cls->string);
                return ESP_ERR_INVALID_ARG;
            }
            c->fp[idx][b] = (float)cJSON_GetNumberValue(v);
        }
        c->fp_valid[idx] = true;
    }
    return ESP_OK;
}

static esp_err_t merge_into(sb_config_t *c, const cJSON *root, char *err, size_t len)
{
    if (!cJSON_IsObject(root)) {
        put_err(err, len, "%s", "config must be a JSON object");
        return ESP_ERR_INVALID_ARG;
    }
    const cJSON *it;
    cJSON_ArrayForEach(it, root)
    {
        esp_err_t e = ESP_OK;
        if (strcmp(it->string, "device_id") == 0) {
            e = take_string(it, c->device_id, sizeof(c->device_id), it->string, err, len);
        } else if (strcmp(it->string, "wifi") == 0) {
            const char *keys[] = { "ssid", "pass" };
            char *dsts[] = { c->wifi_ssid, c->wifi_pass };
            const size_t sizes[] = { sizeof(c->wifi_ssid), sizeof(c->wifi_pass) };
            e = merge_section(it, keys, dsts, sizes, 2, "wifi", err, len);
        } else if (strcmp(it->string, "mqtt") == 0) {
            const char *keys[] = { "uri", "user", "pass" };
            char *dsts[] = { c->mqtt_uri, c->mqtt_user, c->mqtt_pass };
            const size_t sizes[] = { sizeof(c->mqtt_uri), sizeof(c->mqtt_user), sizeof(c->mqtt_pass) };
            e = merge_section(it, keys, dsts, sizes, 3, "mqtt", err, len);
        } else if (strcmp(it->string, "alerts") == 0) {
            e = merge_alerts(it, c, err, len);
        } else if (strcmp(it->string, "sensitivity") == 0) {
            e = take_int(it, 0, 100, &c->sensitivity, it->string, err, len);
        } else if (strcmp(it->string, "energy_mode") == 0) {
            const char *m = cJSON_GetStringValue(it);
            if (m != NULL && strcmp(m, "normal") == 0) {
                c->energy = SB_ENERGY_NORMAL;
            } else if (m != NULL && strcmp(m, "night") == 0) {
                c->energy = SB_ENERGY_NIGHT;
            } else {
                put_err(err, len, "%s must be \"normal\" or \"night\"", it->string);
                e = ESP_ERR_INVALID_ARG;
            }
        } else if (strcmp(it->string, "fingerprints") == 0) {
            e = merge_fingerprints(it, c, err, len);
        } else {
            put_err(err, len, "unknown key %s", it->string);
            e = ESP_ERR_NOT_FOUND;
        }
        if (e != ESP_OK) {
            return e;
        }
    }
    return ESP_OK;
}

static cJSON *build_json(const sb_config_t *c, bool hide)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "device_id", c->device_id);
    cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wifi, "ssid", c->wifi_ssid);
    cJSON_AddStringToObject(wifi, "pass", hide && c->wifi_pass[0] ? "***" : c->wifi_pass);
    cJSON *mqtt = cJSON_AddObjectToObject(root, "mqtt");
    cJSON_AddStringToObject(mqtt, "uri", c->mqtt_uri);
    cJSON_AddStringToObject(mqtt, "user", c->mqtt_user);
    cJSON_AddStringToObject(mqtt, "pass", hide && c->mqtt_pass[0] ? "***" : c->mqtt_pass);
    cJSON *alerts = cJSON_AddObjectToObject(root, "alerts");
    for (int i = 0; i < SB_CLASS_N; i++) {
        cJSON *a = cJSON_AddObjectToObject(alerts, sb_class_name(i));
        cJSON_AddNumberToObject(a, "r", c->alert[i].r);
        cJSON_AddNumberToObject(a, "g", c->alert[i].g);
        cJSON_AddNumberToObject(a, "b", c->alert[i].b);
        cJSON_AddNumberToObject(a, "vib", c->alert[i].vib);
    }
    cJSON_AddNumberToObject(root, "sensitivity", c->sensitivity);
    cJSON_AddStringToObject(root, "energy_mode", c->energy == SB_ENERGY_NIGHT ? "night" : "normal");
    cJSON *fps = cJSON_AddObjectToObject(root, "fingerprints");
    for (int i = 0; i < SB_CLASS_N; i++) {
        if (!c->fp_valid[i]) {
            cJSON_AddNullToObject(fps, sb_class_name(i));
            continue;
        }
        cJSON *arr = cJSON_AddArrayToObject(fps, sb_class_name(i));
        for (int b = 0; b < SB_FP_BANDS; b++) {
            cJSON_AddItemToArray(arr, cJSON_CreateNumber(c->fp[i][b]));
        }
    }
    return root;
}

static esp_err_t write_file(const sb_config_t *c)
{
    cJSON *root = build_json(c, false);
    char *text = cJSON_Print(root);
    cJSON_Delete(root);
    if (text == NULL) {
        return ESP_ERR_NO_MEM;
    }
    FILE *f = fopen(SB_CONFIG_TMP, "w");
    if (f == NULL) {
        cJSON_free(text);
        return ESP_FAIL;
    }
    size_t n = strlen(text);
    size_t w = fwrite(text, 1, n, f);
    fclose(f);
    cJSON_free(text);
    if (w != n) {
        remove(SB_CONFIG_TMP);
        return ESP_FAIL;
    }
    if (rename(SB_CONFIG_TMP, SB_CONFIG_PATH) != 0) {
        remove(SB_CONFIG_TMP);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return NULL;
    }
    char *buf = malloc(SB_CONFIG_MAX_LEN + 1);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    size_t n = fread(buf, 1, SB_CONFIG_MAX_LEN, f);
    fclose(f);
    buf[n] = '\0';
    return buf;
}

esp_err_t config_load(void)
{
    sb_config_t c;
    set_defaults(&c);
    esp_err_t ret = ESP_OK;
    char *text = read_file(SB_CONFIG_PATH);
    if (text == NULL) {
        ESP_LOGW(TAG, "no %s, writing defaults", SB_CONFIG_PATH);
        ret = write_file(&c);
    } else {
        cJSON *root = cJSON_Parse(text);
        free(text);
        char err[96] = "";
        if (root == NULL || merge_into(&c, root, err, sizeof(err)) != ESP_OK) {
            ESP_LOGE(TAG, "invalid %s (%s), restoring defaults", SB_CONFIG_PATH, root ? err : "parse error");
            set_defaults(&c);
            ret = write_file(&c);
        }
        cJSON_Delete(root);
    }
    lock();
    cfg = c;
    unlock();
    ESP_LOGI(TAG, "loaded: device=%s ssid=\"%s\" mqtt=\"%s\" sensitivity=%d energy=%s", c.device_id, c.wifi_ssid,
             c.mqtt_uri, c.sensitivity, c.energy == SB_ENERGY_NIGHT ? "night" : "normal");
    return ret;
}

void config_get(sb_config_t *out)
{
    lock();
    *out = cfg;
    unlock();
}

esp_err_t config_save(void)
{
    lock();
    sb_config_t c = cfg;
    unlock();
    return write_file(&c);
}

esp_err_t config_reset(void)
{
    sb_config_t c;
    set_defaults(&c);
    esp_err_t e = write_file(&c);
    if (e == ESP_OK) {
        lock();
        cfg = c;
        unlock();
    }
    return e;
}

esp_err_t config_merge_json(const char *json, char *err, size_t err_len)
{
    cJSON *root = cJSON_Parse(json);
    if (root == NULL) {
        put_err(err, err_len, "%s", "invalid JSON");
        return ESP_ERR_INVALID_ARG;
    }
    lock();
    sb_config_t c = cfg;
    unlock();
    esp_err_t e = merge_into(&c, root, err, err_len);
    cJSON_Delete(root);
    if (e != ESP_OK) {
        return e;
    }
    e = write_file(&c);
    if (e != ESP_OK) {
        put_err(err, err_len, "%s", "flash write failed");
        return e;
    }
    lock();
    cfg = c;
    unlock();
    return ESP_OK;
}

esp_err_t config_set_path(const char *path, const char *value, char *err, size_t err_len)
{
    char keys[96];
    if (strlen(path) >= sizeof(keys)) {
        put_err(err, err_len, "%s", "key path too long");
        return ESP_ERR_INVALID_SIZE;
    }
    strcpy(keys, path);
    cJSON *root = cJSON_CreateObject();
    cJSON *node = root;
    char *save = NULL;
    char *tok = strtok_r(keys, ".", &save);
    while (tok != NULL) {
        char *next = strtok_r(NULL, ".", &save);
        if (next == NULL) {
            char *end = NULL;
            double num = strtod(value, &end);
            if (end != value && *end == '\0') {
                cJSON_AddNumberToObject(node, tok, num);
            } else {
                cJSON_AddStringToObject(node, tok, value);
            }
        } else {
            node = cJSON_AddObjectToObject(node, tok);
        }
        tok = next;
    }
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t e = config_merge_json(text, err, err_len);
    cJSON_free(text);
    return e;
}

char *config_to_json(bool hide_secrets)
{
    lock();
    sb_config_t c = cfg;
    unlock();
    cJSON *root = build_json(&c, hide_secrets);
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return text;
}
