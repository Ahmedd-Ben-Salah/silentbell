#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "alert.h"
#include "detector.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw_test.h"
#include "power.h"

int hw_pwr_cmd(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "cause") == 0) {
        printf("PWR cause=%s\n", power_wake_cause());
        return 0;
    }
    if (strcmp(argv[1], "pm") == 0) {
        power_dump();
        return 0;
    }
    if (strcmp(argv[1], "deep") == 0 || strcmp(argv[1], "night") == 0) {
        bool sound = strcmp(argv[1], "night") == 0;
        uint32_t s = argc > 2 ? (uint32_t)atoi(argv[2]) : (sound ? 0 : 5);
        printf("PWR sleeping timer=%lus sound=%d\n", (unsigned long)s, sound);
        detector_stop();
        alert_stop();
        vTaskDelay(pdMS_TO_TICKS(200));
        power_deep_sleep(s, sound, true);
    }
    printf("usage: pwr cause | pm | deep [s] | night [s]\n");
    return 1;
}
