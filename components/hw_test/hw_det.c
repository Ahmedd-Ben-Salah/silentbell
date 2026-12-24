#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "alert.h"
#include "detector.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"
#include "storage.h"

static void print_stats(void)
{
    detector_stats_t s;
    detector_get_stats(&s);
    printf("DET stat running=%d windows=%lu fire=%lu doorbell=%lu baby=%lu log_drops=%lu worst=%lld us floor=%.0f mV\n",
           s.running, (unsigned long)s.windows, (unsigned long)s.events[SB_CLASS_FIRE],
           (unsigned long)s.events[SB_CLASS_DOORBELL], (unsigned long)s.events[SB_CLASS_BABY],
           (unsigned long)s.log_drops, (long long)s.worst_us, s.floor_mv);
}

int hw_det_cmd(int argc, char **argv)
{
    const char *sub = argc > 1 ? argv[1] : "stat";
    int arg = argc > 2 ? atoi(argv[2]) : 0;
    if (strcmp(sub, "start") == 0) {
        printf("DET start %s\n", detector_start() == ESP_OK ? "ok" : "failed");
    } else if (strcmp(sub, "stop") == 0) {
        detector_stop();
        printf("DET stopped\n");
    } else if (strcmp(sub, "run") == 0) {
        int sec = arg > 0 && arg <= 300 ? arg : 20;
        detector_set_verbose(argc > 3 && strcmp(argv[3], "v") == 0);
        detector_start();
        printf("DET run %d s\n", sec);
        vTaskDelay(pdMS_TO_TICKS(sec * 1000));
        detector_set_verbose(false);
        print_stats();
        printf("DET run done\n");
    } else if (strcmp(sub, "alert") == 0 && argc > 2) {
        int c = sb_class_from_name(argv[2]);
        if (c < 0) {
            printf("DET unknown class %s\n", argv[2]);
            return 1;
        }
        alert_init();
        alert_trigger((sb_class_t)c);
        printf("DET alert %s\n", argv[2]);
    } else if (strcmp(sub, "quiet") == 0) {
        alert_stop();
        printf("DET alert stopped\n");
    } else {
        print_stats();
    }
    return 0;
}
