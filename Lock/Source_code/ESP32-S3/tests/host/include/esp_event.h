#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "esp_netif.h"

typedef const char *esp_event_base_t;
typedef struct {
    esp_netif_ip_info_t ip_info;
} ip_event_got_ip_t;

#define IP_EVENT "IP_EVENT"
#define WIFI_EVENT "WIFI_EVENT"
#define IP_EVENT_STA_GOT_IP 1
#define WIFI_EVENT_STA_DISCONNECTED 2

esp_err_t esp_event_loop_create_default(void);
esp_err_t esp_event_handler_register(esp_event_base_t base, int32_t id, void *handler, void *arg);
