#pragma once

#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t camera_capture_to_file(const char *path, size_t *len);

#ifdef __cplusplus
}
#endif
