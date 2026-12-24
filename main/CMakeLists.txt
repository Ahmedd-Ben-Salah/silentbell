idf_component_register(SRCS "main.c" "night.c"
                       INCLUDE_DIRS "."
                       REQUIRES hw_test storage detector net power alert audio esp_timer gesture)
