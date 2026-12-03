#include "app_event.h"
#include "app_fsm.h"
#include "esp_timer.h"
#include "freertos/task.h"

#define EVENT_QUEUE_LENGTH 16
static QueueHandle_t s_events;

bool AppEvent_Init(void)
{
    s_events = xQueueCreate(EVENT_QUEUE_LENGTH, sizeof(app_event_t));
    return s_events != NULL;
}

bool AppEvent_Send(const app_event_t *event)
{
    app_event_t queued = *event;
    queued.timestamp = esp_timer_get_time();
    return s_events && xQueueSend(s_events, &queued, 0) == pdTRUE;
}

bool AppEvent_SendKey(char key)
{
    const app_event_t event = {.type = EVT_KEY, .key = key};
    return AppEvent_Send(&event);
}

bool AppEvent_Post(app_event_type_t type)
{
    const app_event_t event = {.type = type};
    return AppEvent_Send(&event);
}

static void fsm_task(void *arg)
{
    (void)arg;
    app_event_t event;
    while (true) {
        if (xQueueReceive(s_events, &event, pdMS_TO_TICKS(100)) == pdTRUE) {
            FSM_Tick();
            FSM_HandleEvent(&event);
        }
        FSM_Tick();
    }
}

bool FSM_Task_Start(void)
{
    return s_events && xTaskCreatePinnedToCore(fsm_task, "fsm", 6144, NULL, 5, NULL, 1) == pdPASS;
}

