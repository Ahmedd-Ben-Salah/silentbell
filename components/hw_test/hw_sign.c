#include <stdint.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "gesture.h"
#include "hw_test.h"
#include "mbedtls/base64.h"

static int sign_list(void)
{
    DIR *d = opendir(GESTURE_DIR);
    if (d == NULL) {
        printf("SIGN no directory\n");
        return 1;
    }
    struct dirent *e;
    int n = 0;
    while ((e = readdir(d)) != NULL) {
        char path[300];
        struct stat sb;
        snprintf(path, sizeof(path), "%s/%s", GESTURE_DIR, e->d_name);
        if (stat(path, &sb) == 0 && S_ISREG(sb.st_mode)) {
            printf("SIGN file %s %ld\n", e->d_name, (long)sb.st_size);
            n++;
        }
    }
    closedir(d);
    printf("SIGN files=%d\n", n);
    return 0;
}

static int sign_put(const char *name, long offset, const char *b64)
{
    static unsigned char buf[1024];
    size_t len = 0;
    if (mbedtls_base64_decode(buf, sizeof(buf), &len, (const unsigned char *)b64, strlen(b64)) != 0) {
        printf("SIGN put error base64\n");
        return 1;
    }
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", GESTURE_DIR, name);
    mkdir(GESTURE_DIR, 0775);
    FILE *f = fopen(path, offset == 0 ? "wb" : "ab");
    if (f == NULL) {
        printf("SIGN put error open\n");
        return 1;
    }
    long pos = ftell(f);
    if (offset != 0 && pos != offset) {
        fclose(f);
        printf("SIGN put error offset %ld != %ld\n", offset, pos);
        return 1;
    }
    size_t w = fwrite(buf, 1, len, f);
    fclose(f);
    printf("SIGN put ok %ld\n", offset + (long)w);
    return w == len ? 0 : 1;
}

static int sign_run(const char *name)
{
    gesture_result_t r;
    esp_err_t err = gesture_run_file(name, &r);
    if (err != ESP_OK) {
        printf("SIGN run error %s\n", esp_err_to_name(err));
        return 1;
    }
    printf("SIGN run %s gesture=%s command=%s score=%.2f box=%d,%d,%d,%d img=%dx%d decode_ms=%lld infer_ms=%lld total_ms=%lld\n",
           name, gesture_name(r.gesture), gesture_command(r.gesture), r.score,
           r.box[0], r.box[1], r.box[2], r.box[3], r.width, r.height,
           (long long)(r.decode_us / 1000), (long long)(r.infer_us / 1000), (long long)(r.total_us / 1000));
    return 0;
}

static int sign_get(const char *name)
{
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", GESTURE_DIR, name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        printf("SIGN get error open\n");
        return 1;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    printf("CAM DUMP BEGIN %ld\n", size);
    uint8_t buf[64];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        printf("CAM HEX ");
        for (size_t i = 0; i < n; i++) {
            printf("%02x", buf[i]);
        }
        printf("\n");
    }
    fclose(f);
    printf("CAM DUMP END\n");
    return 0;
}

int hw_sign_cmd(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "list") == 0) {
        return sign_list();
    }
    if (strcmp(argv[1], "put") == 0 && argc == 5) {
        return sign_put(argv[2], atol(argv[3]), argv[4]);
    }
    if (strcmp(argv[1], "run") == 0 && argc == 3) {
        return sign_run(argv[2]);
    }
    if (strcmp(argv[1], "do") == 0 && argc == 3) {
        esp_err_t err = gesture_request(argv[2]);
        printf("SIGN queued %s\n", esp_err_to_name(err));
        return err == ESP_OK ? 0 : 1;
    }
    if (strcmp(argv[1], "get") == 0 && argc == 3) {
        return sign_get(argv[2]);
    }
    if (strcmp(argv[1], "rm") == 0 && argc == 3) {
        char path[64];
        snprintf(path, sizeof(path), "%s/%s", GESTURE_DIR, argv[2]);
        printf("SIGN rm %s\n", remove(path) == 0 ? "ok" : "error");
        return 0;
    }
    if (strcmp(argv[1], "mem") == 0) {
        gesture_print_memory();
        return 0;
    }
    printf("usage: sign list | put <name> <offset> <b64> | run <name> | do <name> | rm <name> | mem\n");
    return 1;
}
