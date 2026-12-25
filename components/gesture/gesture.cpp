#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "cJSON.h"
#include "dl_detect_base.hpp"
#include "dl_detect_yolo11_postprocessor.hpp"
#include "dl_image_jpeg.hpp"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gesture.h"

extern "C" {
#include "alert.h"
#include "audio.h"
#include "camera.h"
#include "net.h"
#include "storage.h"
}

#define MODEL_PARTITION "model"
#define MODEL_NAME "gesture_yolo11n_320_s8.espdl"
#define SCORE_THR 0.40f
#define NMS_THR 0.70f
#define TOP_K 5
#define TASK_CORE 0
#define TASK_PRIO 1
#define CAMERA_REQ "@camera"
#define CAMERA_FILE "cam.jpg"
#define COUNTDOWN_BLINKS 3
#define CAMERA_MUTE_MS 4000
#define CAMERA_GUARD_MS 500
#define TASK_STACK 12288
#define MAX_JPEG (256 * 1024)
#define T_RESULT "silentbell/sign/result"

static const char *TAG = "gesture";
static const char *names[] = { "palm", "fist", "like", "peace", "none" };
static const char *commands[] = { "stop_alarm", "sos", "light_off", "light_on", "none" };

class GestureYolo : public dl::detect::DetectImpl {
public:
    GestureYolo()
    {
        bool param_copy = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) >= 9 * 1024 * 1024;
        m_model = new dl::Model(MODEL_PARTITION, MODEL_NAME, fbs::MODEL_LOCATION_IN_FLASH_PARTITION, 0,
                                dl::MEMORY_MANAGER_GREEDY, nullptr, param_copy);
        m_model->minimize();
        m_image_preprocessor = new dl::image::ImagePreprocessor(m_model, {0, 0, 0}, {255, 255, 255});
        m_image_preprocessor->enable_letterbox({114, 114, 114});
        m_postprocessor = new dl::detect::yolo11PostProcessor(
            m_model, m_image_preprocessor, SCORE_THR, NMS_THR, TOP_K, {{8, 8, 4, 4}, {16, 16, 8, 8}, {32, 32, 16, 16}});
    }
};

static GestureYolo *detector;
static SemaphoreHandle_t lock;
static QueueHandle_t requests;
static esp_pm_lock_handle_t cpu_lock;

const char *gesture_name(gesture_t g)
{
    return names[g <= GESTURE_NONE ? g : GESTURE_NONE];
}

const char *gesture_command(gesture_t g)
{
    return commands[g <= GESTURE_NONE ? g : GESTURE_NONE];
}

static esp_err_t load_model(void)
{
    if (detector != nullptr) {
        return ESP_OK;
    }
    size_t before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t before_int = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    int64_t t0 = esp_timer_get_time();
    detector = new GestureYolo();
    ESP_LOGI(TAG, "model loaded in %lld ms, PSRAM used %u KB, internal used %u KB",
             (long long)((esp_timer_get_time() - t0) / 1000),
             (unsigned)((before - heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) / 1024),
             (unsigned)((before_int - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)) / 1024));
    return ESP_OK;
}

static uint8_t *read_file(const char *path, size_t *len)
{
    struct stat sb;
    if (stat(path, &sb) != 0 || sb.st_size <= 0 || sb.st_size > MAX_JPEG) {
        return nullptr;
    }
    uint8_t *buf = (uint8_t *)heap_caps_malloc(sb.st_size, MALLOC_CAP_SPIRAM);
    if (buf == nullptr) {
        return nullptr;
    }
    FILE *f = fopen(path, "rb");
    if (f == nullptr) {
        heap_caps_free(buf);
        return nullptr;
    }
    *len = fread(buf, 1, sb.st_size, f);
    fclose(f);
    return buf;
}

esp_err_t gesture_run_file(const char *name, gesture_result_t *out)
{
    char path[64];
    snprintf(path, sizeof(path), "%s/%s", GESTURE_DIR, name);
    memset(out, 0, sizeof(*out));
    out->gesture = GESTURE_NONE;
    xSemaphoreTake(lock, portMAX_DELAY);
    net_radio_awake(true);
    esp_err_t err = load_model();
    size_t len = 0;
    uint8_t *jpeg = err == ESP_OK ? read_file(path, &len) : nullptr;
    if (jpeg == nullptr) {
        net_radio_awake(false);
        xSemaphoreGive(lock);
        return ESP_ERR_NOT_FOUND;
    }
    esp_pm_lock_acquire(cpu_lock);
    int64_t t0 = esp_timer_get_time();
    dl::image::jpeg_img_t jpeg_img = { .data = jpeg, .data_len = len };
    dl::image::img_t img = dl::image::sw_decode_jpeg(jpeg_img, dl::image::DL_IMAGE_PIX_TYPE_RGB888);
    heap_caps_free(jpeg);
    int64_t t1 = esp_timer_get_time();
    if (img.data == nullptr) {
        esp_pm_lock_release(cpu_lock);
        net_radio_awake(false);
        xSemaphoreGive(lock);
        return ESP_ERR_INVALID_ARG;
    }
    auto &results = detector->run(img);
    int64_t t2 = esp_timer_get_time();
    esp_pm_lock_release(cpu_lock);
    net_radio_awake(false);
    out->width = img.width;
    out->height = img.height;
    out->decode_us = t1 - t0;
    out->infer_us = t2 - t1;
    out->total_us = t2 - t0;
    for (const auto &r : results) {
        if (r.category >= 0 && r.category < GESTURE_NONE && r.score > out->score) {
            out->gesture = (gesture_t)r.category;
            out->score = r.score;
            for (int i = 0; i < 4; i++) {
                out->box[i] = r.box[i];
            }
        }
    }
    heap_caps_free(img.data);
    xSemaphoreGive(lock);
    return ESP_OK;
}

static void execute(gesture_t g)
{
    switch (g) {
    case GESTURE_PALM:
        alert_stop();
        break;
    case GESTURE_FIST:
        alert_trigger(SB_CLASS_SOS);
        history_append("sos", "gesture");
        net_publish_event("sos", "gesture", nullptr);
        break;
    case GESTURE_LIKE:
        alert_stop();
        break;
    case GESTURE_PEACE:
        alert_show(255, 255, 255);
        break;
    default:
        alert_stop();
        break;
    }
}

static void publish_result(const char *name, esp_err_t err, const gesture_result_t *r)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "file", name);
    if (err != ESP_OK) {
        cJSON_AddStringToObject(o, "error", err == ESP_ERR_NOT_FOUND ? "file not found" : "decode failed");
    } else {
        cJSON_AddStringToObject(o, "gesture", gesture_name(r->gesture));
        cJSON_AddStringToObject(o, "command", gesture_command(r->gesture));
        cJSON_AddNumberToObject(o, "score", (int)(r->score * 100 + 0.5f) / 100.0);
        cJSON *box = cJSON_AddArrayToObject(o, "box");
        for (int i = 0; i < 4; i++) {
            cJSON_AddItemToArray(box, cJSON_CreateNumber(r->box[i]));
        }
        cJSON_AddNumberToObject(o, "infer_ms", (double)(r->infer_us / 1000));
        cJSON_AddNumberToObject(o, "total_ms", (double)(r->total_us / 1000));
    }
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (s != nullptr) {
        printf("SIGN %s\n", s);
        net_publish(T_RESULT, s, 1, 0);
        cJSON_free(s);
    }
}

static void gesture_task(void *arg)
{
    char name[33];
    for (;;) {
        if (xQueueReceive(requests, name, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        gesture_result_t r = {};
        esp_err_t err = ESP_OK;
        if (strcmp(name, CAMERA_REQ) == 0) {
            for (int i = 0; i < COUNTDOWN_BLINKS; i++) {
                alert_show(255, 255, 255);
                vTaskDelay(pdMS_TO_TICKS(200));
                alert_show(0, 0, 0);
                vTaskDelay(pdMS_TO_TICKS(400));
            }
            char path[48];
            snprintf(path, sizeof(path), "%s/%s", GESTURE_DIR, CAMERA_FILE);
            size_t len = 0;
            audio_mute_ms(CAMERA_MUTE_MS);
            net_radio_awake(true);
            err = camera_capture_to_file(path, &len);
            net_radio_awake(false);
            audio_mute_ms(CAMERA_GUARD_MS);
            strlcpy(name, CAMERA_FILE, sizeof(name));
            ESP_LOGI(TAG, "camera %s %u bytes", esp_err_to_name(err), (unsigned)len);
        }
        if (err == ESP_OK) {
            alert_show(60, 60, 60);
            err = gesture_run_file(name, &r);
        }
        if (err == ESP_OK) {
            execute(r.gesture);
            char detail[48];
            snprintf(detail, sizeof(detail), "%s %s %.2f", name, gesture_name(r.gesture), r.score);
            history_append("sign", detail);
        } else {
            alert_stop();
        }
        publish_result(name, err, &r);
    }
}

esp_err_t gesture_request_camera(void)
{
    return gesture_request(CAMERA_REQ);
}

esp_err_t gesture_start(void)
{
    if (requests != nullptr) {
        return ESP_OK;
    }
    mkdir(GESTURE_DIR, 0775);
    lock = xSemaphoreCreateMutex();
    requests = xQueueCreate(4, 33);
    esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "yolo", &cpu_lock);
    BaseType_t ok = xTaskCreatePinnedToCore(gesture_task, "gesture", TASK_STACK, nullptr, TASK_PRIO, nullptr, TASK_CORE);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t gesture_request(const char *name)
{
    if (requests == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    char buf[33];
    strlcpy(buf, name, sizeof(buf));
    return xQueueSend(requests, buf, 0) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

void gesture_print_memory(void)
{
    printf("SIGN mem psram_free=%u KB internal_free=%u KB model=%s\n",
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           detector != nullptr ? "loaded" : "not loaded");
}
