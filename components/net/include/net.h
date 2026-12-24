#pragma once

#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    bool wifi_up;
    bool mqtt_up;
    bool time_ok;
    int rssi;
    char ip[16];
    int reconnects;
    int published;
    int received;
} net_status_t;

esp_err_t net_start(void);
void net_get_status(net_status_t *out);
void net_publish_event(const char *cls, const char *detail, const char *when);
void net_publish_state(void);
int net_publish(const char *topic, const char *msg, int qos, int retain);

typedef void (*net_sign_cb_t)(const char *name);
void net_set_sign_handler(net_sign_cb_t cb);
void net_radio_awake(bool awake);
