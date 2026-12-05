idf_component_register(
    SRCS "main.c"
         "vibe_app.c"
         "vibe_ui.c"
         "../assets/fonts/vibe_key_font_24.c"
         "vibe_wire.c"
         "vibe_adpcm.c"
         "vibe_motion.c"
         "vibe_ble.c"
         "../assets/fonts/vibe_key_font_16.c"
         "demo_navigation.c"
         "ui_pixel.c"
         "ui_pixel_math.c"
         "demo_display.c"
         "demo_button.c"
         "demo_audio.c"
         "demo_battery.c"
         "demo_radio.c"
         "demo_wifi.c"
         "demo_ble.c"
         "demo_low_power.c"
    INCLUDE_DIRS "."
    REQUIRES bsp bt esp_event esp_driver_usb_serial_jtag esp_hw_support esp_netif esp_timer esp_wifi nvs_flash
)

# lv_font_conv's portable include guard must match ESP-IDF's flat LVGL headers.
target_compile_definitions(${COMPONENT_LIB} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE)
