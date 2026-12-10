idf_component_register(
    SRCS "main.c" "gfx.c" "scene_show.c" "chime.c" "config.c" "link.c" "board_elecrow_p4_50.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_lcd esp_driver_i2c esp_driver_i2s esp_driver_uart esp_driver_gpio esp_timer
)
