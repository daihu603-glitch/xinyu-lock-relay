idf_component_register(SRCS "main.c" "src/usb_face.cpp" "src/lock_ble.c" "src/lock_diag.c" "src/camera_preview.c" "src/o1st7789.c" "src/lvgl_app.c" "src/ui.c" "src/app_fsm.c" "src/app_event.c" "src/lock_action.c" "src/servo.c" "src/buzzer.c" "src/keypad.c" "src/fpm383c.c" "src/biometric.c" "src/phone_service.c" "src/fm225.c" "src/lock_store.c" "src/vibration.c" "src/syn6288.c" "src/rfid_app.c" "src/cloud.c" "src/lan_identity.c" "src/door_sensor.c" "src/lock_ota.c"
                    INCLUDE_DIRS "." "inc"
                    REQUIRES usb bt esp_psram esp_rom espressif__usb_host_uvc esp_lcd esp_driver_spi esp_driver_gpio esp_timer esp_driver_i2c espressif__esp_lvgl_port espressif__servo esp_driver_uart abobija__rc522 esp_wifi esp_netif esp_https_server esp_http_client app_update mbedtls nvs_flash esp_event )

set(LOCK_LAN_CERT_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE PATH "Directory containing the lock's LAN TLS certificate and key")
set(lan_cert "${LOCK_LAN_CERT_DIR}/lan-cert.pem")
set(lan_key "${LOCK_LAN_CERT_DIR}/lan-key.pem")
if(CONFIG_ESP_HTTPS_SERVER_ENABLE AND EXISTS "${lan_cert}" AND EXISTS "${lan_key}")
    target_add_binary_data(${COMPONENT_LIB} "${lan_cert}" TEXT)
    target_add_binary_data(${COMPONENT_LIB} "${lan_key}" TEXT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LOCK_LAN_TLS)
elseif(NOT CONFIG_LOCK_LAN_TOKEN STREQUAL "")
    message(STATUS "LAN certificate files absent: the lock will provision its own identity.")
endif()

set(LOCK_OTA_PUBLIC_KEY "${CMAKE_CURRENT_SOURCE_DIR}/ota-public.pem" CACHE FILEPATH "Public PEM key for signed OTA manifests")
if(LOCK_OTA_PUBLIC_KEY)
    if(NOT EXISTS "${LOCK_OTA_PUBLIC_KEY}")
        message(FATAL_ERROR "LOCK_OTA_PUBLIC_KEY does not exist")
    endif()
    configure_file("${LOCK_OTA_PUBLIC_KEY}" "${CMAKE_CURRENT_BINARY_DIR}/ota-public.pem" COPYONLY)
    target_add_binary_data(${COMPONENT_LIB} "${CMAKE_CURRENT_BINARY_DIR}/ota-public.pem" TEXT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE LOCK_OTA_SIGNED)
endif()
