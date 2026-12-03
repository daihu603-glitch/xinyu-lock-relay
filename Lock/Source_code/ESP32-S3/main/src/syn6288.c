#include "syn6288.h"

#include <string.h>

#include "driver/uart.h"
#include "esp_log.h"

enum {
    FRAME_MAX_BYTES = 206,
    FRAME_HEADER_BYTES = 5,
    TEXT_MAX_BYTES = FRAME_MAX_BYTES - FRAME_HEADER_BYTES - 1,
};

esp_err_t Syn6288_Init(void)
{
    const uart_config_t config = {
        .baud_rate = 9600,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_driver_install(SYN_UART_PORT, 1024, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }

    err = uart_param_config(SYN_UART_PORT, &config);
    if (err == ESP_OK) {
        err = uart_set_pin(SYN_UART_PORT, SYN_TX_PIN, SYN_RX_PIN,
                           UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    if (err != ESP_OK) {
        uart_driver_delete(SYN_UART_PORT);
    }
    return err;
}

void Syn6288_PlayText(const char *text)
{
    if (text == NULL || !uart_is_driver_installed(SYN_UART_PORT)) {
        return;
    }

    const size_t text_len = strnlen(text, TEXT_MAX_BYTES + 1);
    if (text_len > TEXT_MAX_BYTES) {
        return;
    }

    uint8_t frame[FRAME_MAX_BYTES];
    // The data length covers the command, encoding, text and checksum.
    const uint16_t data_len = (uint16_t)(text_len + 3);
    frame[0] = 0xFD;
    frame[1] = (uint8_t)(data_len >> 8);
    frame[2] = (uint8_t)data_len;
    frame[3] = 0x01; // Synthesize speech.
    frame[4] = 0x00; // GB2312.
    memcpy(frame + FRAME_HEADER_BYTES, text, text_len);

    const size_t checksum_pos = FRAME_HEADER_BYTES + text_len;
    uint8_t checksum = 0;
    for (size_t i = 0; i < checksum_pos; i++) {
        checksum ^= frame[i];
    }
    frame[checksum_pos] = checksum;

    const size_t frame_len = checksum_pos + 1;
    if (uart_write_bytes(SYN_UART_PORT, frame, frame_len) != (int)frame_len) {
        ESP_LOGW("SYN6288", "Speech frame send failed");
    }
}
