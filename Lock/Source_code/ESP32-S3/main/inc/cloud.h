#pragma once

#include <stdint.h>
#include "phone_service.h"

typedef enum { NET_LAN, NET_REMOTE, NET_SOURCE_COUNT } net_source_t;

typedef struct {
    int64_t expires_at;
    uint32_t sequence;
    net_source_t source;
    bool maintenance;
    char pin[16];
} net_unlock_t;

typedef struct {
    char ssid[33];
    char password[65];
} lock_wifi_profile_t;

bool Cloud_Start(bool local_healthy);
void net_unlock_reply(const net_unlock_t *request, phone_status_t status, uint8_t seconds);
void lock_wifi_open_setup(void);
#define LOCK_SETUP_CODE_SIZE 130
bool lock_wifi_setup_code(char code[LOCK_SETUP_CODE_SIZE]);
