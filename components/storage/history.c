#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "storage.h"

#define SB_HISTORY_OLD    SB_MOUNT_POINT "/history.1.csv"
#define SB_HISTORY_MAX    (64 * 1024)
#define SB_HISTORY_HEADER "time;class;detail\n"
#define SB_TIME_VALID     1700000000

static SemaphoreHandle_t hist_lock;

static void lock(void)
{
    if (hist_lock == NULL) {
        hist_lock = xSemaphoreCreateMutex();
    }
    xSemaphoreTake(hist_lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(hist_lock);
}

static long file_size(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        return -1;
    }
    return (long)st.st_size;
}

static void clean_field(char *dst, size_t size, const char *src)
{
    size_t j = 0;
    for (size_t i = 0; src != NULL && src[i] != '\0' && j + 1 < size; i++) {
        char ch = src[i];
        dst[j++] = (ch == ';' || ch == '\n' || ch == '\r') ? '_' : ch;
    }
    dst[j] = '\0';
}

esp_err_t history_append(const char *cls, const char *detail)
{
    time_t now = time(NULL);
    char when[32];
    if (now > SB_TIME_VALID) {
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", &tm);
    } else {
        snprintf(when, sizeof(when), "boot+%llds", (long long)(esp_timer_get_time() / 1000000));
    }
    char cl[24], de[48];
    clean_field(cl, sizeof(cl), cls);
    clean_field(de, sizeof(de), detail);

    lock();
    long size = file_size(SB_HISTORY_PATH);
    if (size > SB_HISTORY_MAX) {
        remove(SB_HISTORY_OLD);
        rename(SB_HISTORY_PATH, SB_HISTORY_OLD);
        size = -1;
    }
    FILE *f = fopen(SB_HISTORY_PATH, "a");
    if (f == NULL) {
        unlock();
        return ESP_FAIL;
    }
    if (size <= 0) {
        fputs(SB_HISTORY_HEADER, f);
    }
    int n = fprintf(f, "%s;%s;%s\n", when, cl, de);
    fclose(f);
    unlock();
    return n > 0 ? ESP_OK : ESP_FAIL;
}

int history_read_last(int n, char *buf, size_t len)
{
    if (buf == NULL || len < 2 || n <= 0) {
        return 0;
    }
    buf[0] = '\0';
    lock();
    FILE *f = fopen(SB_HISTORY_PATH, "r");
    if (f == NULL) {
        unlock();
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long start = size > (long)(len - 1) ? size - (long)(len - 1) : 0;
    fseek(f, start, SEEK_SET);
    size_t got = fread(buf, 1, len - 1, f);
    fclose(f);
    unlock();
    buf[got] = '\0';

    long begin = 0;
    if (start > 0 || strncmp(buf, "time;", 5) == 0) {
        char *nl = strchr(buf, '\n');
        begin = nl ? nl - buf + 1 : (long)got;
    }
    long cut = begin;
    int seen = 0;
    for (long i = (long)got - 2; i >= begin; i--) {
        if (buf[i] == '\n' && ++seen == n) {
            cut = i + 1;
            break;
        }
    }
    int lines = 0;
    for (long i = cut; i < (long)got; i++) {
        if (buf[i] == '\n') {
            lines++;
        }
    }
    memmove(buf, buf + cut, got - cut + 1);
    return lines;
}

esp_err_t history_clear(void)
{
    lock();
    remove(SB_HISTORY_OLD);
    int r = remove(SB_HISTORY_PATH);
    unlock();
    return r == 0 ? ESP_OK : ESP_ERR_NOT_FOUND;
}

size_t history_size(void)
{
    long s = file_size(SB_HISTORY_PATH);
    return s > 0 ? (size_t)s : 0;
}
