# Device-only push-to-talk Grok chat; the Host simulator never builds it.
idf_component_register(
    SRCS "app_grok.c" "grok_link.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES app_pet_mic esp_board_manager esp_codec_dev esp_netif esp_wifi lwip esp_timer esp_hw_support
                  heap freertos log)
