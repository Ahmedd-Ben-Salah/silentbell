idf_component_register(SRCS "audio_in.c" "audio_dsp.c" "audio_cls.c"
                       INCLUDE_DIRS "include"
                       REQUIRES esp_adc esp_timer)
