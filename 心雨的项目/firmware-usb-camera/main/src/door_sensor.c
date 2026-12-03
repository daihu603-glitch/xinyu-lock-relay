#include "door_sensor.h"
#include "app_event.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "nvs.h"
#include "sdkconfig.h"
#include <stdatomic.h>

static atomic_uchar s_state;
static atomic_bool s_ajar;
static atomic_bool s_enabled;
static atomic_bool s_available;

uint8_t door_sensor_state(void)
{
    return atomic_load(&s_enabled) ? atomic_load(&s_state) : 0;
}

bool door_sensor_enabled(void) { return atomic_load(&s_enabled); }

esp_err_t door_sensor_set_enabled(bool enabled)
{
    if (!atomic_load(&s_available)) return ESP_ERR_INVALID_STATE;
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("door_contact", NVS_READWRITE, &nvs);
    if (err != ESP_OK) return err;
    err = nvs_set_u8(nvs, "enabled", enabled);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err == ESP_OK) atomic_store(&s_enabled, enabled);
    return err;
}

bool door_sensor_ajar(void)
{
    return door_sensor_state() == 2 && atomic_load(&s_ajar);
}

#ifdef CONFIG_LOCK_DOOR_SENSOR
static void door_sensor_task(void *arg)
{
    (void)arg;
    uint8_t candidate = 0;
    unsigned samples = 0;
    int64_t opened_at = 0;
    for (;;) {
        if (!door_sensor_enabled()) {
            atomic_store(&s_state, 0);
            atomic_store(&s_ajar, false);
            candidate = samples = 0;
            opened_at = 0;
            vTaskDelay(pdMS_TO_TICKS(25));
            continue;
        }
        uint8_t next = gpio_get_level(CONFIG_LOCK_DOOR_GPIO) == CONFIG_LOCK_DOOR_CLOSED_LEVEL ? 1 : 2;
        if (candidate != next) {
            candidate = next;
            samples = 1;
        } else if (samples < 4) {
            samples++;
        }
        uint8_t previous = door_sensor_state();
        if (samples >= 4 && !previous) {
            if (next == 2) opened_at = esp_timer_get_time();
            atomic_store(&s_state, next);
        } else if (samples >= 4 && next != previous) {
            const app_event_t event = {.type = EVT_DOOR, .level = next};
            if (AppEvent_Send(&event)) {
                opened_at = next == 2 ? esp_timer_get_time() : 0;
                atomic_store(&s_ajar, false);
                atomic_store(&s_state, next);
            }
        }
        if (candidate == 2 && door_sensor_state() == 2 && !atomic_load(&s_ajar) &&
            esp_timer_get_time() - opened_at >= 30000000LL) {
            const app_event_t event = {.type = EVT_DOOR, .level = DOOR_OPEN_TOO_LONG};
            if (AppEvent_Send(&event)) atomic_store(&s_ajar, true);
        }
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}
#endif

void door_sensor_start(void)
{
#ifdef CONFIG_LOCK_DOOR_SENSOR
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << CONFIG_LOCK_DOOR_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    if (gpio_config(&config) == ESP_OK &&
        xTaskCreate(door_sensor_task, "door_contact", 2048, NULL, 3, NULL) == pdPASS) {
        nvs_handle_t nvs;
        uint8_t enabled = 0;
        if (nvs_open("door_contact", NVS_READONLY, &nvs) == ESP_OK) {
            (void)nvs_get_u8(nvs, "enabled", &enabled);
            nvs_close(nvs);
        }
        atomic_store(&s_enabled, enabled == 1);
        atomic_store(&s_available, true);
    }
#endif
}
