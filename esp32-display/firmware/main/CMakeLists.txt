idf_component_register(
    SRCS "main.c" "gfx.c" "gfx_text.c" "font_data.c" "fmt.c" "frame.c" "scene_show.c" "scene_active.c" "scene_matrix.c"
         "scene_weather.c" "weather_icons.c" "scene_device.c"
         "scene_settings.c" "settings_parse.c"
         "scene_clip.c" "scene_pick.c" "clip_data.c" "png_tiny.c"
         "chime.c" "config.c" "config_defaults.c" "link.c" "board_elecrow_p4_50.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_lcd esp_driver_i2c esp_driver_i2s esp_driver_uart esp_driver_gpio esp_timer esp_driver_tsens
)
