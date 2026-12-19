# Device-only network service; the Host simulator never builds it.
idf_component_register(SRCS "app_net.c"
    INCLUDE_DIRS "include"
    REQUIRES app_launcher esp_common
    PRIV_REQUIRES esp_wifi esp_netif esp_event esp_http_client mbedtls esp_timer lwip
                  freertos log esp_mosaico_app_recovery)
