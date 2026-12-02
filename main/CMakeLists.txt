idf_component_register(SRCS "app_main.c"
                            "net/net_sntp.c"
                            "ui/ui_display.c"
                            "audio/audio_player.c"
                            "common/common_utils.c"
                       PRIV_REQUIRES spi_flash
                       INCLUDE_DIRS "." "net" "ui" "audio" "common")
