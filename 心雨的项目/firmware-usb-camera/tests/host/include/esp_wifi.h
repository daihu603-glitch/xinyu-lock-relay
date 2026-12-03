#pragma once
#include <stdint.h>
#include "esp_err.h"

typedef struct { int unused; } wifi_init_config_t;
typedef struct {
    union {
        struct {
            uint8_t ssid[32];
            uint8_t password[64];
            uint8_t ssid_len;
            int authmode;
            int max_connection;
            int channel;
        } ap;
        struct {
            uint8_t ssid[32];
            uint8_t password[64];
            struct { int authmode; } threshold;
        } sta;
    };
} wifi_config_t;
typedef struct { uint8_t ssid[32]; } wifi_ap_record_t;
typedef struct { uint8_t reason; } wifi_event_sta_disconnected_t;

#define WIFI_INIT_CONFIG_DEFAULT() (wifi_init_config_t){0}
#define WIFI_IF_STA 0
#define WIFI_IF_AP 1
#define WIFI_STORAGE_RAM 0
#define WIFI_MODE_STA 1
#define WIFI_MODE_APSTA 2
#define WIFI_AUTH_WPA2_PSK 3

esp_err_t esp_wifi_init(const wifi_init_config_t *config);
esp_err_t esp_wifi_set_storage(int storage);
esp_err_t esp_wifi_set_mode(int mode);
esp_err_t esp_wifi_start(void);
esp_err_t esp_wifi_get_mac(int interface, uint8_t *mac);
esp_err_t esp_wifi_set_config(int interface, wifi_config_t *config);
esp_err_t esp_wifi_disconnect(void);
esp_err_t esp_wifi_connect(void);
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap);
