# Device-only microphone level meter; the Host simulator never builds it.
idf_component_register(SRCS "app_pet_mic.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES esp_driver_i2s esp_codec_dev esp_board_manager freertos log)
