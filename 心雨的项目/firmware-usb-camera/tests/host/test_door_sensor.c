#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include "../../main/src/door_sensor.c"

static int64_t now;
static unsigned phase, warned, opened, closed, queue_failures;
static jmp_buf done;

esp_err_t gpio_config(const gpio_config_t *config) { return ESP_OK; }
int gpio_get_level(int pin) { return now < 1000000 || (now >= 36000000 && now < 38000000) ? 0 : 1; }
int64_t esp_timer_get_time(void) { return now; }
esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle) { *handle = NULL; return ESP_OK; }
esp_err_t nvs_set_u8(nvs_handle_t nvs, const char *key, uint8_t enabled) { return ESP_OK; }
esp_err_t nvs_get_u8(nvs_handle_t nvs, const char *key, uint8_t *enabled) { *enabled = 0; return ESP_OK; }
esp_err_t nvs_commit(nvs_handle_t nvs) { return ESP_OK; }
void nvs_close(nvs_handle_t nvs) {}

BaseType_t xTaskCreate(TaskFunction_t function, const char *name, unsigned stack, void *arg, unsigned priority, void *task)
{
    return pdPASS;
}

bool AppEvent_Send(const app_event_t *event)
{
    assert(event->type == EVT_DOOR);
    if (event->level == DOOR_OPEN_TOO_LONG) {
        assert(now >= (opened == 1 ? 31075000 : 68075000));
        if (!queue_failures++) return false;
        warned++;
    } else if (event->level == 1) {
        closed++;
    } else {
        assert(event->level == 2);
        opened++;
    }
    return true;
}

void vTaskDelay(TickType_t ticks)
{
    now += ticks * 1000;
    if (!phase && now >= 100000) {
        assert(!door_sensor_enabled() && door_sensor_state() == 0);
        assert(door_sensor_set_enabled(true) == ESP_OK);
        phase++;
    }
    if (now == 35000000) assert(warned == 1 && door_sensor_ajar());
    if (now == 37000000) assert(closed == 1 && !door_sensor_ajar());
    if (now == 71000000) {
        assert(warned == 2 && opened == 2 && door_sensor_ajar());
        assert(door_sensor_set_enabled(false) == ESP_OK);
        assert(door_sensor_state() == 0 && !door_sensor_ajar());
        longjmp(done, 1);
    }
}

int main(void)
{
    door_sensor_start();
    if (!setjmp(done)) door_sensor_task(NULL);
    puts("door sensor: opt-in, debounce, 30 s reminder, queue retry, rearm and disable passed");
    return 0;
}
