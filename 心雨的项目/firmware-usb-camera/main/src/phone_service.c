#include "phone_service.h"
#include "app_event.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include <string.h>

#define POLL_LEASE_US 12000000LL
#define OPERATION_LIMIT_US 75000000LL

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_client[PHONE_CLIENT_BYTES], s_operation[PHONE_OPERATION_BYTES];
static uint32_t s_connection, s_operation_id;
static uint8_t s_sequence;
static uint8_t s_reply[PHONE_PACKET_MAX], s_reply_size;
static int64_t s_lease, s_deadline;
static bool s_pending;

static bool live(int64_t now)
{
    return s_pending && now < s_lease && now < s_deadline;
}

void phone_reply(const phone_request_t *request, phone_status_t status, const uint8_t *data, uint8_t size)
{
    if (size > PHONE_DATA_MAX) return;
    portENTER_CRITICAL(&s_lock);
    if (s_pending && request->connection == s_connection && request->sequence == s_sequence &&
        request->operation == s_operation_id) {
        s_reply[0] = PHONE_VERSION;
        s_reply[1] = request->sequence;
        s_reply[2] = status;
        if (size) memcpy(s_reply + 3, data, size);
        s_reply_size = size + 3;
        s_pending = false;
    }
    portEXIT_CRITICAL(&s_lock);
}

static phone_status_t submit(const uint8_t *client, const uint8_t *operation,
                             const uint8_t *packet, uint8_t size, bool bluetooth)
{
    if (size < 3 || size > PHONE_PACKET_MAX || packet[0] != PHONE_VERSION ||
        !packet[1] || packet[2] < PHONE_STATE || packet[2] > PHONE_CHECK_PIN) return PHONE_INVALID;

    int64_t now = esp_timer_get_time();
    app_event_t event = {.type = EVT_PHONE};
    portENTER_CRITICAL(&s_lock);
    bool same_client = s_connection && memcmp(s_client, client, sizeof(s_client)) == 0;
    if (same_client && memcmp(s_operation, operation, sizeof(s_operation)) == 0) {
        portEXIT_CRITICAL(&s_lock);
        return PHONE_OK;
    }
    if (live(now)) {
        portEXIT_CRITICAL(&s_lock);
        return PHONE_BUSY;
    }
    if (!same_client) {
        memcpy(s_client, client, sizeof(s_client));
        if (++s_connection == 0) ++s_connection;
    }
    memcpy(s_operation, operation, sizeof(s_operation));
    if (++s_operation_id == 0) ++s_operation_id;
    s_sequence = packet[1];
    s_reply_size = 0;
    s_lease = now + POLL_LEASE_US;
    s_deadline = now + OPERATION_LIMIT_US;
    s_pending = true;
    event.phone.connection = s_connection;
    event.phone.operation = s_operation_id;
    portEXIT_CRITICAL(&s_lock);

    event.phone.sequence = packet[1];
    event.phone.command = packet[2];
    event.phone.size = size - 3;
    event.phone.bluetooth = bluetooth;
    memcpy(event.phone.data, packet + 3, event.phone.size);
    if (!AppEvent_Send(&event)) phone_reply(&event.phone, PHONE_BUSY, NULL, 0);
    return PHONE_OK;
}

phone_status_t phone_submit(const uint8_t *client, const uint8_t *operation,
                           const uint8_t *packet, uint8_t size)
{
    return submit(client, operation, packet, size, false);
}

phone_status_t phone_submit_ble(const uint8_t *client, const uint8_t *operation,
                                const uint8_t *packet, uint8_t size)
{
    if (size < 3 || packet[2] != PHONE_UNLOCK_PIN) return PHONE_INVALID;
    return submit(client, operation, packet, size, true);
}

phone_status_t phone_result(const uint8_t *client, const uint8_t *operation,
                            uint8_t *packet, uint8_t *size)
{
    int64_t now = esp_timer_get_time();
    phone_status_t status = PHONE_NOT_FOUND;
    portENTER_CRITICAL(&s_lock);
    if (s_connection && memcmp(s_client, client, sizeof(s_client)) == 0 &&
        memcmp(s_operation, operation, sizeof(s_operation)) == 0) {
        if (s_reply_size) {
            memcpy(packet, s_reply, s_reply_size);
            *size = s_reply_size;
            status = PHONE_OK;
        } else if (live(now)) {
            s_lease = now + POLL_LEASE_US;
            status = PHONE_PENDING;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    return status;
}

bool phone_request_active(const phone_request_t *request)
{
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    bool active = s_connection == request->connection && s_operation_id == request->operation && live(now);
    portEXIT_CRITICAL(&s_lock);
    return active;
}

