idf_component_register(SRCS "app_game_runtime.c" "app_game_view.c" "app_ui_text.c"
                            "app_ui_view.c" "app_ui_scenes.c" "app_scene_sound.c" "app_ui_view_apps.c"
                            "app_ui_view_games.c" "app_ui_view_info.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "private"
    REQUIRES examples_common
    PRIV_REQUIRES app_game app_grok app_launcher app_net app_pet_mic raylib-lite-engine
                  esp_driver_gpio esp_driver_ledc esp_timer esp_driver_i2s esp_board_manager
                  examples_audio)
target_compile_definitions(${COMPONENT_LIB} PRIVATE RAYLIB_LITE_GAME_NATIVE=1)
