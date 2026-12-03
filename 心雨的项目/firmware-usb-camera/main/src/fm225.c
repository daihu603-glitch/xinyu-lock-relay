#include "fm225.h"
#include <stdbool.h>
#include <string.h>
#include "driver/uart.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "esp_timer.h"
#include "pins.h"
#include "sdkconfig.h"

#define MID_REPLY 0x00
#define MID_VERIFY 0x12
#define MID_ENROLL_SINGLE 0x1D
#define MID_DELUSER 0x20
#define FACE_TIMEOUT_SECONDS 10
#define FRAME_PAYLOAD_MAX 256

static const char *TAG = "fm225";

esp_err_t fm225_init(void)
{
#if CONFIG_LOCK_USB_CAMERA
    return ESP_ERR_NOT_SUPPORTED;
#elif defined(CONFIG_ESP_CONSOLE_UART) && CONFIG_ESP_CONSOLE_UART_NUM == 0
    ESP_LOGE(TAG, "UART0 is reserved by the console");
    return ESP_ERR_INVALID_STATE;
#else
    const uart_config_t config = {
        .baud_rate = FM_BAUD, .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(uart_param_config(FACE_UART_PORT, &config), TAG, "config");
    ESP_RETURN_ON_ERROR(uart_set_pin(FACE_UART_PORT, FM_TX, FM_RX,
                                    UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE), TAG, "pins");
    return uart_driver_install(FACE_UART_PORT, 1024, 0, 0, NULL, 0);
#endif
}

static bool read_bytes(uint8_t *out, size_t size, int64_t deadline)
{
    while (size > 0) {
        int64_t left = deadline - esp_timer_get_time();
        if (left <= 0) return false;
        TickType_t wait = pdMS_TO_TICKS(left > 50000 ? 50 : (left + 999) / 1000);
        int got = uart_read_bytes(FACE_UART_PORT, out, size, wait ? wait : 1);
        if (got < 0) return false;
        size -= (size_t)got;
        out += got;
    }
    return true;
}

static esp_err_t command(uint8_t mid, const uint8_t *data, uint8_t len, uint16_t *id)
{
    uint8_t frame[41] = {0xEF, 0xAA, mid, 0, len};
    memcpy(frame + 5, data, len);
    for (unsigned i = 2; i < 5u + len; i++) frame[5u + len] ^= frame[i];
    ESP_RETURN_ON_ERROR(uart_flush_input(FACE_UART_PORT), TAG, "flush");
    if (uart_write_bytes(FACE_UART_PORT, frame, len + 6) != len + 6) return ESP_FAIL;

    int64_t deadline = esp_timer_get_time() + (FACE_TIMEOUT_SECONDS + 2) * 1000000LL;
    bool saw_ef = false;
    uint8_t byte;
    while (read_bytes(&byte, 1, deadline)) {
        if (!saw_ef || byte != 0xAA) {
            saw_ef = byte == 0xEF;
            continue;
        }
        saw_ef = false;
        uint8_t hdr[3];
        if (!read_bytes(hdr, sizeof(hdr), deadline)) return ESP_ERR_TIMEOUT;
        size_t length = (size_t)hdr[1] * 256 + hdr[2];
        if (length > FRAME_PAYLOAD_MAX) return ESP_ERR_INVALID_SIZE;
        uint8_t body[FRAME_PAYLOAD_MAX + 1];
        if (!read_bytes(body, length + 1, deadline)) return ESP_ERR_TIMEOUT;
        uint8_t check = hdr[0] ^ hdr[1] ^ hdr[2];
        for (size_t i = 0; i <= length; i++) check ^= body[i];
        if (check != 0 || hdr[0] != MID_REPLY || length < 2 || body[0] != mid) continue;
        if (body[1] != 0) {
            ESP_LOGW(TAG, "command 0x%02x rejected, result %u", mid, body[1]);
            if (mid == MID_DELUSER && body[1] == 8) return ESP_OK;
            return body[1] == 13 ? ESP_ERR_TIMEOUT : ESP_FAIL;
        }
        if (id != NULL) {
            size_t required = mid == MID_VERIFY ? 38 : 5;
            if (length != required) return ESP_ERR_INVALID_RESPONSE;
            *id = (uint16_t)((body[2] << 8) | body[3]);
        }
        return ESP_OK;
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t fm225_verify(uint16_t *id)
{
    const uint8_t args[] = {0, FACE_TIMEOUT_SECONDS};
    return command(MID_VERIFY, args, sizeof(args), id);
}

esp_err_t fm225_enroll(uint16_t *id)
{
    const uint8_t args[35] = {[34] = FACE_TIMEOUT_SECONDS};
    return command(MID_ENROLL_SINGLE, args, sizeof(args), id);
}

esp_err_t fm225_delete(uint16_t id)
{
    const uint8_t args[] = {(uint8_t)(id >> 8), (uint8_t)id};
    return command(MID_DELUSER, args, sizeof(args), NULL);
}


