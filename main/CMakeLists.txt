# See the build system documentation in IDF programming guide
# for more information about component CMakeLists.txt files.
set(srcs "main.c" "comm_server.c" "config_server.c" "realdash.c" "slcan.c" "can.c" "ble.c" "wifi_network.c" "gvret.c" "wc_uart.c" "elm327.c" "mqtt.c" "sleep_mode.c" "autopid.c" "expression_parser.c" "wc_mdns.c" "wc_timer.c" "dev_status.c" "led_ws2812.c" "oled_display.c")
set(requires   esp_timer esp_wifi nvs_flash fatfs vfs driver esp-tls esp_adc esp_eth log app_update esp_http_server bt spiffs freertos mqtt json debug_logs ha_webhooks filesystem)

# CAN backend: chips with the CAN-FD capable TWAI controller (ESP32-C5, ...) cannot use the
# legacy driver/twai.h API and use the node based esp_twai_onchip driver instead.
if(IDF_TARGET STREQUAL "esp32c5")
    list(APPEND srcs "can_twai_onchip.c")
    list(APPEND requires esp_driver_twai esp_driver_gpio esp_driver_rmt esp_driver_i2c esp_netif)

    # sdkconfig.defaults.esp32c5 is only used when sdkconfig is generated. An sdkconfig that already
    # exists (e.g. created before the defaults were present) wins over it, so catch that early.
    # (CONFIG_* values are not available yet in the early requirements-expansion pass, hence the guard)
    if(CONFIG_IDF_TARGET AND (NOT "${CONFIG_PARTITION_TABLE_CUSTOM_FILENAME}" STREQUAL "partitions_weact_esp32c5.csv"
       OR NOT CONFIG_HTTPD_WS_SUPPORT OR NOT CONFIG_BT_BLE_42_FEATURES_SUPPORTED))
        message(FATAL_ERROR
            "The sdkconfig does not contain the WeAct ESP32-C5 settings (sdkconfig.defaults.esp32c5): "
            "partition table '${CONFIG_PARTITION_TABLE_CUSTOM_FILENAME}', "
            "HTTPD_WS_SUPPORT=${CONFIG_HTTPD_WS_SUPPORT}, BT_BLE_42_FEATURES_SUPPORTED=${CONFIG_BT_BLE_42_FEATURES_SUPPORTED}. "
            "It was generated without them. Delete 'sdkconfig', 'sdkconfig.old' and the 'build' folder "
            "(ESP-IDF: Full Clean), then run 'Set Espressif Device Target' -> esp32c5 again "
            "(or use tools/weact_c5/build.sh).")
    endif()
else()
    list(APPEND srcs "can_twai_legacy.c")
endif()

idf_component_register(
    SRCS "hw_config.c" "wc_timer.c" "autopid.c" "ftp.c" "" "${srcs}"        # list the source files of this component
    INCLUDE_DIRS "."    # optional, add here public include directories
    PRIV_INCLUDE_DIRS   # optional, add here private include directories
    REQUIRES   "${requires}"         # optional, list the public requirements (component names)
    PRIV_REQUIRES       # optional, list the private requirements
    EMBED_FILES "homepage_full.html"
)
