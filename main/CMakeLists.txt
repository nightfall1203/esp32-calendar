idf_component_register(SRCS "app_main.c"
                            "net/net_sntp.c"
                            "net/web_server.c"
                            "net/weather.c"
                            "ui/ui_display.c"
                            "ui/ssd1306.c"
                            "ui/keypad.c"
                            "alarm/alarm.c"
                            "audio/audio_player.c"
                            "audio/audio_voice.c"
                            "common/common_utils.c"
                            "common/lunar.c"
                            "common/pomodoro.c"
                       PRIV_REQUIRES spi_flash esp_wifi nvs_flash esp_netif esp_event driver
                                     esp_http_client json esp_http_server
                       INCLUDE_DIRS "." "net" "ui" "audio" "common" "alarm")
