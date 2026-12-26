idf_component_register(SRCS "main.cpp" "board.cpp" "ui.cpp" "network.cpp" "storage.cpp" "history.cpp" "xiaozhi.cpp" "api.cpp" "ota.cpp" "radio.cpp" "feed.cpp"
    INCLUDE_DIRS "." EMBED_FILES "deskfont.bin"
    REQUIRES esp_wifi esp_event esp_netif nvs_flash esp_http_client esp_timer
             esp_driver_usb_serial_jtag esp_driver_gpio esp_driver_ledc esp_driver_spi esp_driver_i2s esp_driver_i2c mbedtls json esp_app_format esp_ringbuf
             app_update esp_http_server esp_netif esp_partition)

# Drawing and animation are the only code where speed is visible.
set_source_files_properties(ui.cpp board.cpp main.cpp PROPERTIES COMPILE_OPTIONS "-O2")
