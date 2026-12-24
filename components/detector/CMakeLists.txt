idf_component_register(SRCS "detector.c"
                       INCLUDE_DIRS "include"
                       REQUIRES audio alert storage esp_timer esp_driver_gpio net gesture)
