#include "keypad.h"

#include <stddef.h>
#include "pins.h"
#include "app_event.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "KEYPAD"

// PCF8574 bit numbers, ordered top to bottom and left to right.
static const uint8_t s_row_pins[] = {5, 6, 7, 0};
static const uint8_t s_col_pins[] = {1, 2, 3, 4};
static const char s_keymap[4][4] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'},
};

static int keypad_find(i2c_master_bus_handle_t bus)
{
    // The PCF8574 and PCF8574A each have eight possible addresses.
    static const uint8_t bases[] = {0x20, 0x38};
    for (size_t range = 0; range < sizeof(bases); range++) {
        for (uint8_t address = bases[range]; address < bases[range] + 8; address++) {
            if (i2c_master_probe(bus, address, 50) == ESP_OK) {
                return address;
            }
        }
    }
    return -1;
}

static i2c_master_dev_handle_t keypad_attach(i2c_master_bus_handle_t bus)
{
    bool missing_reported = false;
    bool attach_failed = false;
    for (;;) {
        int address = keypad_find(bus);
        if (address < 0) {
            if (!missing_reported) {
                ESP_LOGI(TAG, "Waiting for PCF8574 keypad");
                missing_reported = true;
            }
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        const i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = address,
            .scl_speed_hz = 100000,
        };
        i2c_master_dev_handle_t keypad;
        esp_err_t err = i2c_master_bus_add_device(bus, &config, &keypad);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Keypad ready at 0x%02X", (unsigned)address);
            return keypad;
        }
        if (!attach_failed) {
            ESP_LOGW(TAG, "Keypad setup failed: %s", esp_err_to_name(err));
            attach_failed = true;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

// Returns the key character, zero for no key, or -1 for an I2C error.
static int keypad_scan(i2c_master_dev_handle_t keypad)
{
    int key = 0;
    for (size_t row = 0; row < sizeof(s_row_pins); row++) {
        uint8_t out = (uint8_t)(0xFFu & ~(1u << s_row_pins[row]));
        uint8_t in;
        if (i2c_master_transmit_receive(keypad, &out, 1, &in, 1, 50) != ESP_OK) {
            return -1;
        }
        for (size_t col = 0; col < sizeof(s_col_pins); col++) {
            if ((in & (1u << s_col_pins[col])) == 0) {
                if (key != 0) {
                    return -1; // Ignore ambiguous multi-key input.
                }
                key = s_keymap[row][col];
            }
        }
    }
    return key;
}

static void task_keypad(void *arg)
{
    (void)arg;
    const i2c_master_bus_config_t config = {
        .i2c_port = -1,
        .sda_io_num = KEY_I2C_SDA,
        .scl_io_num = KEY_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    bool init_failed = false;
    esp_err_t err;
    while ((err = i2c_new_master_bus(&config, &bus)) != ESP_OK) {
        if (!init_failed) {
            ESP_LOGW(TAG, "I2C bus setup failed: %s", esp_err_to_name(err));
            init_failed = true;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    i2c_master_dev_handle_t keypad = keypad_attach(bus);

    // Require three matching scans for both press and release.
    int pressed_key = 0;
    int candidate = 0;
    int stable = 0;

    while (1) {
        int key = keypad_scan(keypad);
        if (key < 0) {
            stable = 0;
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        if (key != candidate) {
            candidate = key;
            stable = 1;
        } else if (stable < 3) {
            stable++;
        }

        if (stable == 3 && candidate != pressed_key) {
            pressed_key = candidate;
            if (pressed_key != 0) {
                AppEvent_SendKey((char)pressed_key);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(30));
    }
}

void Keypad_Start(void)
{
    if (xTaskCreate(task_keypad, "keypad", 4096, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Unable to start keypad task");
    }
}
