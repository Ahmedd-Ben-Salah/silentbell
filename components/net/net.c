#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include "alert.h"
#include "audio.h"
#include "cJSON.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mqtt_client.h"
#include "net.h"
#include "nvs_flash.h"
#include "storage.h"

#define T_STATUS      "silentbell/status"
#define T_STATE       "silentbell/state"
#define T_EVENT       "silentbell/event"
#define T_HIST_GET    "silentbell/history/get"
#define T_HIST        "silentbell/history"
#define T_CONFIG      "silentbell/config"
#define T_CONFIG_ACK  "silentbell/config/ack"
#define T_CALL        "silentbell/call"
#define T_SIGN        "silentbell/sign"
#define KEEPALIVE_S   30
#define HIST_MAX      40
#define HIST_BUF      3072
#define TZ_TUNIS      "CET-1"

static const char *TAG = "net";
static esp_mqtt_client_handle_t mqtt;
static net_status_t st;
static bool sntp_started;
static bool wifi_running;
static char uri[128], user[33], pass[65], client_id[33];
static net_sign_cb_t sign_cb;

void net_set_sign_handler(net_sign_cb_t cb)
{
    sign_cb = cb;
}

static void time_string(char *out, size_t len)
{
    time_t now = time(NULL);
    if (now > 1700000000) {
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(out, len, "%Y-%m-%d %H:%M:%S", &tm);
    } else {
        snprintf(out, len, "boot+%llds", (long long)(esp_timer_get_time() / 1000000));
    }
}

static int publish(const char *topic, const char *msg, int qos, int retain)
{
    if (mqtt == NULL || !st.mqtt_up) {
        return -1;
    }
    int id = esp_mqtt_client_enqueue(mqtt, topic, msg, 0, qos, retain, true);
    if (id >= 0) {
        st.published++;
    }
    return id;
}

int net_publish(const char *topic, const char *msg, int qos, int retain)
{
    return publish(topic, msg, qos, retain);
}

void net_publish_state(void)
{
    sb_config_t cfg;
    config_get(&cfg);
    sb_class_t cls;
    bool active = alert_active(&cls);
    char when[32];
    time_string(when, sizeof(when));
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "device", cfg.device_id);
    cJSON_AddStringToObject(o, "time", when);
    cJSON_AddNumberToObject(o, "uptime_s", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddStringToObject(o, "alert", active ? sb_class_name(cls) : "none");
    cJSON_AddStringToObject(o, "energy_mode", cfg.energy == SB_ENERGY_NIGHT ? "night" : "normal");
    cJSON_AddNumberToObject(o, "sensitivity", cfg.sensitivity);
    cJSON_AddNumberToObject(o, "rssi", st.rssi);
    cJSON_AddStringToObject(o, "ip", st.ip);
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (s != NULL) {
        publish(T_STATE, s, 1, 1);
        cJSON_free(s);
    }
}

void net_publish_event(const char *cls, const char *detail, const char *when)
{
    char now[32];
    if (when == NULL) {
        time_string(now, sizeof(now));
        when = now;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "time", when);
    cJSON_AddStringToObject(o, "class", cls);
    cJSON_AddStringToObject(o, "detail", detail);
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (s != NULL) {
        publish(T_EVENT, s, 1, 0);
        cJSON_free(s);
    }
    net_publish_state();
}

static void answer_history(const char *payload, int len)
{
    char arg[8] = "";
    if (len > 0 && len < (int)sizeof(arg)) {
        memcpy(arg, payload, len);
    }
    int n = atoi(arg);
    if (n <= 0 || n > HIST_MAX) {
        n = 20;
    }
    char *buf = malloc(HIST_BUF);
    if (buf == NULL) {
        return;
    }
    int got = history_read_last(n, buf, HIST_BUF);
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(o, "events");
    char *save = NULL;
    for (char *line = strtok_r(buf, "\n", &save); line != NULL; line = strtok_r(NULL, "\n", &save)) {
        char *a = strchr(line, ';');
        char *b = a ? strchr(a + 1, ';') : NULL;
        if (a == NULL || b == NULL) {
            continue;
        }
        *a = '\0';
        *b = '\0';
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "time", line);
        cJSON_AddStringToObject(e, "class", a + 1);
        cJSON_AddStringToObject(e, "detail", b + 1);
        cJSON_AddItemToArray(arr, e);
    }
    free(buf);
    cJSON_AddNumberToObject(o, "count", got);
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (s != NULL) {
        publish(T_HIST, s, 1, 0);
        cJSON_free(s);
    }
}

static void answer_config(const char *payload, int len)
{
    char *json = malloc(len + 1);
    if (json == NULL) {
        return;
    }
    memcpy(json, payload, len);
    json[len] = '\0';
    char err[96] = "";
    esp_err_t e = config_merge_json(json, err, sizeof(err));
    bool needs_restart = strstr(json, "\"wifi\"") != NULL || strstr(json, "\"mqtt\"") != NULL;
    free(json);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", e == ESP_OK);
    if (e != ESP_OK) {
        cJSON_AddStringToObject(o, "error", err[0] ? err : esp_err_to_name(e));
    } else {
        cJSON_AddBoolToObject(o, "restart_needed", needs_restart);
        char *cfg = config_to_json(true);
        if (cfg != NULL) {
            cJSON_AddItemToObject(o, "config", cJSON_Parse(cfg));
            cJSON_free(cfg);
        }
    }
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (s != NULL) {
        publish(T_CONFIG_ACK, s, 1, 0);
        cJSON_free(s);
    }
    if (e == ESP_OK) {
        sb_config_t cfg;
        config_get(&cfg);
        audio_cls_set_sensitivity(cfg.sensitivity);
        net_publish_state();
    }
}

static bool topic_is(const esp_mqtt_event_handle_t ev, const char *t)
{
    return ev->topic_len == (int)strlen(t) && strncmp(ev->topic, t, ev->topic_len) == 0;
}

static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t ev = data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        st.mqtt_up = true;
        ESP_LOGI(TAG, "MQTT connected, session_present=%d", ev->session_present);
        esp_mqtt_client_subscribe_single(mqtt, T_HIST_GET, 1);
        esp_mqtt_client_subscribe_single(mqtt, T_CONFIG, 1);
        esp_mqtt_client_subscribe_single(mqtt, T_CALL, 1);
        esp_mqtt_client_subscribe_single(mqtt, T_SIGN, 1);
        publish(T_STATUS, "online", 1, 1);
        net_publish_state();
        break;
    case MQTT_EVENT_DISCONNECTED:
        st.mqtt_up = false;
        st.reconnects++;
        ESP_LOGW(TAG, "MQTT disconnected");
        break;
    case MQTT_EVENT_DATA:
        if (ev->current_data_offset != 0 || ev->data_len != ev->total_data_len) {
            ESP_LOGW(TAG, "fragmented message ignored (%d bytes)", ev->total_data_len);
            break;
        }
        st.received++;
        if (topic_is(ev, T_HIST_GET)) {
            answer_history(ev->data, ev->data_len);
        } else if (topic_is(ev, T_CONFIG)) {
            answer_config(ev->data, ev->data_len);
        } else if (topic_is(ev, T_CALL)) {
            char who[25] = "alexa";
            int n = 0;
            for (int i = 0; i < ev->data_len && n < (int)sizeof(who) - 1; i++) {
                char c = ev->data[i];
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-') {
                    who[n++] = c;
                }
            }
            if (n > 0 && !(n == 1 && who[0] == '1')) {
                who[n] = '\0';
            } else {
                strcpy(who, "alexa");
            }
            alert_trigger(SB_CLASS_CALL);
            history_append("call", who);
            net_publish_event("call", who, NULL);
        } else if (topic_is(ev, T_SIGN)) {
            char name[33];
            int n = 0;
            for (int i = 0; i < ev->data_len && n < (int)sizeof(name) - 1; i++) {
                char c = ev->data[i];
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.') {
                    name[n++] = c;
                }
            }
            name[n] = '\0';
            if (n > 0 && sign_cb != NULL) {
                sign_cb(name);
            }
        }
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "MQTT error");
        break;
    default:
        break;
    }
}

static void start_mqtt(void)
{
    if (mqtt != NULL || uri[0] == '\0') {
        return;
    }
    esp_mqtt_client_config_t c = {
        .broker.address.uri = uri,
        .credentials.client_id = client_id,
        .credentials.username = user[0] ? user : NULL,
        .credentials.authentication.password = pass[0] ? pass : NULL,
        .session.last_will.topic = T_STATUS,
        .session.last_will.msg = "offline",
        .session.last_will.qos = 1,
        .session.last_will.retain = 1,
        .session.disable_clean_session = true,
        .session.keepalive = KEEPALIVE_S,
        .buffer.size = 2048,
        .task.priority = 4,
    };
    mqtt = esp_mqtt_client_init(&c);
    esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, on_mqtt, NULL);
    esp_mqtt_client_start(mqtt);
    ESP_LOGI(TAG, "MQTT client started: %s as %s", uri, client_id);
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        st.wifi_up = false;
        st.ip[0] = '\0';
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        snprintf(st.ip, sizeof(st.ip), IPSTR, IP2STR(&e->ip_info.ip));
        st.wifi_up = true;
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            st.rssi = ap.rssi;
        }
        ESP_LOGI(TAG, "Wi-Fi up, IP %s, RSSI %d dBm", st.ip, st.rssi);
        if (!sntp_started) {
            esp_sntp_config_t sc = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
            esp_netif_sntp_init(&sc);
            sntp_started = true;
        }
        start_mqtt();
    }
}

static void time_task(void *arg)
{
    while (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(2000)) != ESP_OK) {
        if (!sntp_started) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    st.time_ok = true;
    char now[32];
    time_string(now, sizeof(now));
    ESP_LOGI(TAG, "time synchronised: %s (Africa/Tunis)", now);
    history_append("time", "ntp");
    net_publish_state();
    vTaskDelete(NULL);
}

esp_err_t net_start(void)
{
    sb_config_t cfg;
    config_get(&cfg);
    setenv("TZ", TZ_TUNIS, 1);
    tzset();
    if (cfg.wifi_ssid[0] == '\0') {
        ESP_LOGW(TAG, "no Wi-Fi SSID in config.json, network disabled");
        return ESP_ERR_INVALID_STATE;
    }
    snprintf(uri, sizeof(uri), "%s", cfg.mqtt_uri);
    snprintf(user, sizeof(user), "%s", cfg.mqtt_user);
    snprintf(pass, sizeof(pass), "%s", cfg.mqtt_pass);
    snprintf(client_id, sizeof(client_id), "%s", cfg.device_id);

    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        e = nvs_flash_init();
    }
    ESP_ERROR_CHECK(e);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wc));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    wifi_config_t w = { 0 };
    strlcpy((char *)w.sta.ssid, cfg.wifi_ssid, sizeof(w.sta.ssid));
    strlcpy((char *)w.sta.password, cfg.wifi_pass, sizeof(w.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &w));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    wifi_running = true;
    xTaskCreatePinnedToCore(time_task, "ntp_wait", 3072, NULL, 3, NULL, 0);
    ESP_LOGI(TAG, "Wi-Fi station started, SSID %s", cfg.wifi_ssid);
    return ESP_OK;
}

void net_radio_awake(bool awake)
{
    if (wifi_running) {
        esp_wifi_set_ps(awake ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM);
    }
}

void net_get_status(net_status_t *out)
{
    if (st.wifi_up) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            st.rssi = ap.rssi;
        }
    }
    *out = st;
}
