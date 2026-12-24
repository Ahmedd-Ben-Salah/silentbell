idf_component_register(SRCS "storage.c" "config.c" "history.c"
                       INCLUDE_DIRS "include"
                       REQUIRES json esp_timer)
