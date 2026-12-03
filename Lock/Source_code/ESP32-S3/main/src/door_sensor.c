#include "door_sensor.h"
#include "app_event.h"
#include "driver/gpio.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include <stdatomic.h>

static atomic_uchar s_state;

uint8_t door_sensor_state(void)
{
    return atomic_load(&s_state);
}

#ifdef CONFIG_LOCK_DOOR_SENSOR
static void door_sensor_task(void *arg)
{
    (void)arg;
    uint8_t candidate = 0;
    unsigned samples = 0;
    for (;;) {
        uint8_t next = gpio_get_level(CONFIG_LOCK_DOOR_GPIO) == CONFIG_LOCK_DOOR_CLOSED_LEVEL ? 1 : 2;
        if (candidate != next) {
            candidate = next;
            samples = 1;
        } else if (samples < 4) {
            samples++;
        }
        uint8_t previous = door_sensor_state();
        if (samples >= 4 && !previous) {
            atomic_store(&s_state, next);
        } else if (samples >= 4 && next != previous) {
            const app_event_t event = {.type = EVT_DOOR, .level = next};
            if (AppEvent_Send(&event)) atomic_store(&s_state, next);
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
    if (gpio_config(&config) == ESP_OK) {
        xTaskCreate(door_sensor_task, "door_contact", 2048, NULL, 3, NULL);
    }
#endif
}
