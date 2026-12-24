#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_timer.h"
#include "hw_test.h"
#include "storage.h"

int hw_df_cmd(int argc, char **argv)
{
    size_t total = 0, used = 0;
    esp_err_t e = storage_info(&total, &used);
    printf("DF littlefs %s total=%u used=%u free=%u history=%u bytes\n", esp_err_to_name(e), (unsigned)total,
           (unsigned)used, (unsigned)(total - used), (unsigned)history_size());
    return e == ESP_OK ? 0 : 1;
}

int hw_cfg_cmd(int argc, char **argv)
{
    char err[96] = "";
    if (argc >= 4 && strcmp(argv[1], "set") == 0) {
        esp_err_t e = config_set_path(argv[2], argv[3], err, sizeof(err));
        printf("CFG set %s=%s -> %s %s\n", argv[2], argv[3], esp_err_to_name(e), err);
        return e == ESP_OK ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "reset") == 0) {
        esp_err_t e = config_reset();
        printf("CFG reset -> %s\n", esp_err_to_name(e));
        return e == ESP_OK ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "reload") == 0) {
        esp_err_t e = config_load();
        printf("CFG reload -> %s\n", esp_err_to_name(e));
        return e == ESP_OK ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "file") == 0) {
        FILE *f = fopen(SB_CONFIG_PATH, "r");
        if (f == NULL) {
            printf("CFG no file\n");
            return 1;
        }
        char line[128];
        while (fgets(line, sizeof(line), f) != NULL) {
            fputs(line, stdout);
        }
        fclose(f);
        printf("\nCFG file end\n");
        return 0;
    }
    bool all = argc >= 2 && strcmp(argv[1], "all") == 0;
    char *text = config_to_json(!all);
    printf("CFG %s\n", text ? text : "(null)");
    cJSON_free(text);
    return 0;
}

int hw_hist_cmd(int argc, char **argv)
{
    if (argc >= 2 && strcmp(argv[1], "clear") == 0) {
        esp_err_t e = history_clear();
        printf("HIST clear -> %s\n", esp_err_to_name(e));
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "fill") == 0) {
        int n = atoi(argv[2]);
        int64_t t0 = esp_timer_get_time();
        int ok = 0;
        for (int i = 0; i < n; i++) {
            char d[16];
            snprintf(d, sizeof(d), "%dHz", 1000 + i);
            if (history_append("fill", d) == ESP_OK) {
                ok++;
            }
        }
        int64_t dt = esp_timer_get_time() - t0;
        FILE *old = fopen(SB_MOUNT_POINT "/history.1.csv", "r");
        long old_size = 0;
        if (old != NULL) {
            fseek(old, 0, SEEK_END);
            old_size = ftell(old);
            fclose(old);
        }
        printf("HIST fill %d ok=%d total=%lld ms avg=%lld us/line current=%u bytes rotated=%ld bytes\n", n, ok,
               (long long)(dt / 1000), (long long)(n ? dt / n : 0), (unsigned)history_size(), old_size);
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "add") == 0) {
        esp_err_t e = history_append(argv[2], argv[3]);
        printf("HIST add %s %s -> %s\n", argv[2], argv[3], esp_err_to_name(e));
        return e == ESP_OK ? 0 : 1;
    }
    int n = argc >= 2 ? atoi(argv[1]) : 10;
    if (n <= 0) {
        n = 10;
    }
    char *buf = malloc(2048);
    if (buf == NULL) {
        return 1;
    }
    int lines = history_read_last(n, buf, 2048);
    printf("HIST last %d lines (%d returned)\n%s", n, lines, buf);
    printf("HIST end\n");
    free(buf);
    return 0;
}
