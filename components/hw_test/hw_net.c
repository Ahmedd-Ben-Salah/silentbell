#include <stdio.h>
#include <string.h>
#include <time.h>
#include "hw_test.h"
#include "net.h"

int hw_net_cmd(int argc, char **argv)
{
    net_status_t s;
    net_get_status(&s);
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    char when[32];
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm);
    printf("NET wifi=%d ip=%s rssi=%d mqtt=%d time_ok=%d now=%s reconnects=%d published=%d received=%d\n", s.wifi_up,
           s.ip[0] ? s.ip : "-", s.rssi, s.mqtt_up, s.time_ok, when, s.reconnects, s.published, s.received);
    if (argc > 1 && strcmp(argv[1], "state") == 0) {
        net_publish_state();
        printf("NET state published\n");
    }
    return 0;
}
