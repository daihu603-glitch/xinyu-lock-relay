#pragma once
#include <stdbool.h>
#include <stdint.h>

#define PHONE_VERSION 1
#define PHONE_DATA_MAX 17
#define PHONE_PACKET_MAX (3 + PHONE_DATA_MAX)
#define PHONE_CLIENT_BYTES 16
#define PHONE_OPERATION_BYTES 8
#define PHONE_STATE_CAN_CHECK_PIN 0x20
#define PHONE_STATE_DOOR_AJAR 0x40

typedef enum {
    PHONE_STATE = 1, PHONE_UNLOCK_PIN, PHONE_VERIFY_FINGER, PHONE_VERIFY_FACE, PHONE_VERIFY_CARD,
    PHONE_ADMIN_LOGIN, PHONE_ADMIN_LOGOUT, PHONE_SET_PIN, PHONE_ADD_CARD, PHONE_CARD_AT,
    PHONE_REMOVE_CARD, PHONE_ENROLL_FINGER, PHONE_DELETE_FINGER, PHONE_ENROLL_FACE,
    PHONE_DELETE_FACE, PHONE_LOG_AT, PHONE_LOG_V2, PHONE_LAST_OPEN, PHONE_CHECK_PIN
} phone_command_t;

typedef enum {
    PHONE_OK, PHONE_PENDING, PHONE_DENIED, PHONE_ADMIN_REQUIRED, PHONE_BUSY, PHONE_TIMEOUT,
    PHONE_INVALID, PHONE_LOCKOUT, PHONE_NOT_FOUND, PHONE_ERROR, PHONE_NOT_CONFIGURED, PHONE_CANCELLED
} phone_status_t;

typedef struct {
    uint32_t connection, operation;
    uint8_t sequence;
    uint8_t command;
    uint8_t size;
    bool bluetooth;
    uint8_t data[PHONE_DATA_MAX];
} phone_request_t;

bool phone_request_active(const phone_request_t *request);
phone_status_t phone_submit(const uint8_t *client, const uint8_t *operation,
                           const uint8_t *packet, uint8_t size);
phone_status_t phone_submit_ble(const uint8_t *client, const uint8_t *operation,
                                const uint8_t *packet, uint8_t size);
phone_status_t phone_result(const uint8_t *client, const uint8_t *operation,
                           uint8_t *packet, uint8_t *size);
void phone_reply(const phone_request_t *request, phone_status_t status, const uint8_t *data, uint8_t size);

