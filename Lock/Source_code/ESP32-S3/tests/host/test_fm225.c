#include <stdio.h>
#include <string.h>
#include "fm225.h"
#include "driver/uart.h"

static uint8_t rx_data[1024];
static size_t rx_size, rx_offset;
static uint8_t tx_data[64];
static size_t tx_size;
static int64_t now_us;
static int read_error;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: check failed: %s\n", __func__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int64_t esp_timer_get_time(void)
{
    now_us += 10000;
    return now_us;
}

esp_err_t uart_param_config(uart_port_t port, const uart_config_t *config) { return ESP_OK; }
esp_err_t uart_set_pin(uart_port_t port, int tx, int rx, int rts, int cts) { return ESP_OK; }
esp_err_t uart_driver_install(uart_port_t port, int rx_size, int tx_size, int queue_size, void *queue, int flags) { return ESP_OK; }
esp_err_t uart_flush_input(uart_port_t port) { return ESP_OK; }

int uart_write_bytes(uart_port_t port, const void *data, size_t size)
{
    memcpy(tx_data, data, size);
    tx_size = size;
    return (int)size;
}

int uart_read_bytes(uart_port_t port, void *data, size_t size, TickType_t wait)
{
    if (read_error) return -1;
    if (rx_offset == rx_size) return 0;
    if (size > rx_size - rx_offset) size = rx_size - rx_offset;
    memcpy(data, rx_data + rx_offset, size);
    rx_offset += size;
    return (int)size;
}

static void reset_io(void)
{
    rx_size = rx_offset = tx_size = 0;
    read_error = 0;
    memset(rx_data, 0, sizeof(rx_data));
    memset(tx_data, 0, sizeof(tx_data));
}

static size_t reply(uint8_t *out, uint8_t mid, uint8_t result, const uint8_t *payload, size_t payload_size)
{
    size_t length = payload_size + 2;
    out[0] = 0xEF;
    out[1] = 0xAA;
    out[2] = 0;
    out[3] = (uint8_t)(length >> 8);
    out[4] = (uint8_t)length;
    out[5] = mid;
    out[6] = result;
    if (payload_size) memcpy(out + 7, payload, payload_size);
    uint8_t check = 0;
    for (size_t i = 2; i < 7 + payload_size; ++i) check ^= out[i];
    out[7 + payload_size] = check;
    return payload_size + 8;
}

static void successful_verify(uint16_t id)
{
    uint8_t payload[36] = {(uint8_t)(id >> 8), (uint8_t)id};
    rx_size = reply(rx_data, 0x12, 0, payload, sizeof(payload));
}

static int expected_request(uint8_t mid, const uint8_t *args, size_t size)
{
    uint8_t expected[64] = {0xEF, 0xAA, mid, 0, (uint8_t)size};
    memcpy(expected + 5, args, size);
    for (size_t i = 2; i < 5 + size; ++i) expected[5 + size] ^= expected[i];
    CHECK(tx_size == size + 6);
    CHECK(memcmp(tx_data, expected, tx_size) == 0);
    return 0;
}

static int test_verify_frame_and_id(void)
{
    reset_io();
    successful_verify(0x1234);
    uint16_t id = 0;
    CHECK(fm225_verify(&id) == ESP_OK);
    CHECK(id == 0x1234);
    const uint8_t args[] = {0, 10};
    return expected_request(0x12, args, sizeof(args));
}

static int test_enroll_frame(void)
{
    reset_io();
    uint8_t payload[3] = {0, 7, 0};
    rx_size = reply(rx_data, 0x1D, 0, payload, sizeof(payload));
    uint16_t id = 0;
    CHECK(fm225_enroll(&id) == ESP_OK);
    CHECK(id == 7);
    uint8_t args[35] = {[34] = 10};
    return expected_request(0x1D, args, sizeof(args));
}

static int test_delete_and_missing_user(void)
{
    reset_io();
    rx_size = reply(rx_data, 0x20, 0, NULL, 0);
    CHECK(fm225_delete(0x1234) == ESP_OK);
    const uint8_t args[] = {0x12, 0x34};
    CHECK(expected_request(0x20, args, sizeof(args)) == 0);
    reset_io();
    rx_size = reply(rx_data, 0x20, 8, NULL, 0);
    CHECK(fm225_delete(9) == ESP_OK);
    return 0;
}

static int test_module_errors(void)
{
    reset_io();
    rx_size = reply(rx_data, 0x12, 13, NULL, 0);
    uint16_t id;
    CHECK(fm225_verify(&id) == ESP_ERR_TIMEOUT);
    reset_io();
    rx_size = reply(rx_data, 0x12, 5, NULL, 0);
    CHECK(fm225_verify(&id) == ESP_FAIL);
    return 0;
}

static int test_bad_checksum_then_valid(void)
{
    reset_io();
    successful_verify(0x2222);
    rx_data[7] ^= 1;
    uint8_t valid[64];
    uint8_t payload[36] = {0x01, 0x23};
    size_t size = reply(valid, 0x12, 0, payload, sizeof(payload));
    memcpy(rx_data + rx_size, valid, size);
    rx_size += size;
    uint16_t id = 0;
    CHECK(fm225_verify(&id) == ESP_OK);
    CHECK(id == 0x0123);
    return 0;
}

static int test_wrong_mid_then_valid(void)
{
    reset_io();
    uint8_t payload[36] = {0, 1};
    size_t first = reply(rx_data, 0x1D, 0, payload, 3);
    rx_size = first + reply(rx_data + first, 0x12, 0, payload, sizeof(payload));
    uint16_t id = 0;
    CHECK(fm225_verify(&id) == ESP_OK);
    CHECK(id == 1);
    return 0;
}

static int test_invalid_success_length(void)
{
    reset_io();
    uint8_t payload[35] = {0, 1};
    rx_size = reply(rx_data, 0x12, 0, payload, sizeof(payload));
    uint16_t id;
    CHECK(fm225_verify(&id) == ESP_ERR_INVALID_RESPONSE);
    return 0;
}

static int test_timeout_disconnect_and_oversize(void)
{
    reset_io();
    uint16_t id;
    CHECK(fm225_verify(&id) == ESP_ERR_TIMEOUT);
    reset_io();
    read_error = 1;
    CHECK(fm225_verify(&id) == ESP_ERR_TIMEOUT);
    reset_io();
    const uint8_t header[] = {0xEF, 0xAA, 0, 1, 1};
    memcpy(rx_data, header, sizeof(header));
    rx_size = sizeof(header);
    CHECK(fm225_verify(&id) == ESP_ERR_INVALID_SIZE);
    return 0;
}

int main(void)
{
    int (*tests[])(void) = {
        test_verify_frame_and_id, test_enroll_frame, test_delete_and_missing_user,
        test_module_errors, test_bad_checksum_then_valid, test_wrong_mid_then_valid,
        test_invalid_success_length, test_timeout_disconnect_and_oversize,
    };
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (tests[i]()) return 1;
    }
    printf("fm225: %zu tests passed\n", sizeof(tests) / sizeof(tests[0]));
    return 0;
}
