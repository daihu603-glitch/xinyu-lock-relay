#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define LOCK_PIN_SIZE 16
#define LOCK_UID_SIZE 21
#define LOCK_CARD_CAPACITY 32

typedef enum { LOG_PIN, LOG_FINGER, LOG_FACE, LOG_CARD, LOG_REMOTE, LOG_ADMIN, LOG_TAMPER, LOG_LAN, LOG_DOOR, LOG_BLE } lock_method_t;
typedef struct {
    uint32_t sequence;
    uint32_t boot;
    uint32_t seconds;
    uint8_t method;
    uint8_t result;
    uint32_t epoch;
} lock_record_t;

esp_err_t lock_store_init(void);
bool lock_pin_matches(const char *pin, bool admin);
bool lock_pin_configured(bool admin);
esp_err_t lock_pin_set(const char *pin);
bool lock_admin_can_initialize(void);
esp_err_t lock_admin_initialize(const char *pin);
bool lock_card_allowed(const char *uid);
esp_err_t lock_card_set(const char *uid, bool add);
unsigned lock_card_list(const char **cards);
bool lock_face_allowed(uint16_t id);
esp_err_t lock_face_set(uint16_t id, bool add);
unsigned lock_failures(bool admin);
esp_err_t lock_failures_set(bool admin, unsigned count);
#define LOCK_LOG_CAPACITY 64
void lock_log_append(lock_method_t method, unsigned result);
void lock_log_append_at(lock_method_t method, unsigned result, int64_t monotonic_us);
bool lock_log_after(uint32_t sequence, lock_record_t *record);
uint32_t lock_boot_count(void);
uint32_t lock_clock_epoch(void);
void lock_clock_synchronized(void);
bool lock_log_read(unsigned newest_index, lock_record_t *record);

