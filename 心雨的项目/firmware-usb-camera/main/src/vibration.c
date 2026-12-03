#include "vibration.h"
#include <stdint.h>
#include "app_event.h"
#include "buzzer.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "pins.h"
#include "sdkconfig.h"

#define SAMPLE_MS 10
#define SETTLE_MS 500
#define WINDOW_US 5000000LL
#define COOLDOWN_US 8000000LL
#define MAX_IMPACTS 10

static const char *TAG = "vibration";
static TaskHandle_t s_sound_task;

static void alarm(unsigned level)
{
    const app_event_t event = {.type = EVT_VIBRATION, .level = level};
    AppEvent_Send(&event);
    ESP_LOGW(TAG, "tamper level %u", level);
    if (s_sound_task) xTaskNotify(s_sound_task, level, eSetValueWithOverwrite);
}

static void alarm_sound(void *arg)
{
    (void)arg;
    uint32_t level;
    while (xTaskNotifyWait(0, UINT32_MAX, &level, portMAX_DELAY) == pdTRUE) {
        for (unsigned i = 0; i < level; i++) {
            Beep_Pwm(level == 3 ? 3000 : 2200, 100);
            vTaskDelay(pdMS_TO_TICKS(80));
        }
    }
    vTaskDelete(NULL);
}

static void vibration_task(void *arg)
{
    (void)arg;
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << VIBRATION_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = CONFIG_LOCK_VIB_ACTIVE_LEVEL == 0,
        .pull_down_en = CONFIG_LOCK_VIB_ACTIVE_LEVEL == 1,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&config) != ESP_OK) {
        ESP_LOGE(TAG, "GPIO configuration failed");
        vTaskDelete(NULL);
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(SETTLE_MS));
    bool candidate = false;
    bool active = false;
    int64_t changed = esp_timer_get_time();
    int64_t active_start = 0;
    int64_t impacts[MAX_IMPACTS] = {0};
    unsigned oldest = 0;
    int64_t last_alert = 0;
    unsigned bursts = 0;
    unsigned previous_alert = 0;

    while (true) {
        int64_t now = esp_timer_get_time();
        bool sample = gpio_get_level(VIBRATION_GPIO) == CONFIG_LOCK_VIB_ACTIVE_LEVEL;
        if (sample != candidate) {
            candidate = sample;
            changed = now;
        }

        while (bursts && now - impacts[oldest] >= WINDOW_US) {
            oldest = (oldest + 1) % MAX_IMPACTS;
            bursts--;
        }
        if (bursts == 0 && !active) previous_alert = 0;
        if (candidate != active && now - changed >= CONFIG_LOCK_VIB_DEBOUNCE_MS * 1000LL) {
            active = candidate;
            if (active) {
                active_start = now;
                unsigned newest = (oldest + MAX_IMPACTS + bursts - 1) % MAX_IMPACTS;
                if (bursts == 0 || now - impacts[newest] >= CONFIG_LOCK_VIB_BURST_GAP_MS * 1000LL) {
                    impacts[(oldest + bursts) % MAX_IMPACTS] = now;
                    if (bursts < MAX_IMPACTS) bursts++;
                    else oldest = (oldest + 1) % MAX_IMPACTS;
                    ESP_LOGI(TAG, "impacts in 5s: %u", bursts);
                }
            }
        }

        bool sustained = active && now - active_start >= CONFIG_LOCK_VIB_SUSTAIN_MS * 1000LL;
        unsigned level = sustained || bursts >= CONFIG_LOCK_VIB_SEVERE_COUNT ? 3 :
                         bursts >= CONFIG_LOCK_VIB_MEDIUM_COUNT ? 2 : 0;
        if (level > previous_alert &&
            (previous_alert != 0 || last_alert == 0 || now - last_alert >= COOLDOWN_US)) {
            previous_alert = level;
            last_alert = now;
            alarm(level);
        }

        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
}

void Vibration_Start(void)
{
    if (xTaskCreate(alarm_sound, "tamper_sound", 3072, NULL, 4, &s_sound_task) != pdPASS) {
        ESP_LOGE(TAG, "sound task creation failed");
    }
    if (xTaskCreate(vibration_task, "vibration", 3072, NULL, 4, NULL) != pdPASS) {
        ESP_LOGE(TAG, "task creation failed");
    }
}

