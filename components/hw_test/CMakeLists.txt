idf_component_register(SRCS "hw_test.c" "hw_led.c" "hw_pin.c" "hw_motor.c" "hw_mic.c" "hw_wake.c" "hw_btn.c" "hw_cam.c" "hw_store.c" "hw_aud.c" "hw_det.c" "hw_net.c" "hw_pwr.c" "hw_sign.c"
                       INCLUDE_DIRS "include"
                       REQUIRES console esp_driver_ledc esp_driver_gpio esp_adc esp_timer esp_rom esp_psram storage json audio alert detector net power gesture mbedtls)
