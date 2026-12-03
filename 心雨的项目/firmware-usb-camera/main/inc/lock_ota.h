#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { LOCK_OTA_IDLE, LOCK_OTA_INSTALLING, LOCK_OTA_FAILED, LOCK_OTA_RESTARTING, LOCK_OTA_CONFIRMED };
uint8_t lock_ota_status(void);
bool lock_ota_supported(void);
void lock_ota_boot_check(bool healthy);
bool lock_ota_install(const char *relay_origin, const char *device_token);
