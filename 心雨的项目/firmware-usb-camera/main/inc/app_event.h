#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "phone_service.h"
#include "cloud.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef enum {
    EVT_KEY, EVT_CARD, EVT_BIOMETRIC, EVT_VIBRATION, EVT_DOOR, EVT_NET_UNLOCK,
    EVT_PHONE, EVT_OTA_REBOOT, EVT_FINGER_TOUCH, EVT_FACE_MATCH
} app_event_type_t;

typedef struct {
    app_event_type_t type;
    int64_t timestamp;
    union {
        char key;
        char uid[21];
        uint8_t level;
        phone_request_t phone;
        net_unlock_t net;
        struct {
            int64_t observed_at;
            uint32_t token;
            uint16_t id;
            esp_err_t status;
        };
    };
} app_event_t;

bool AppEvent_Init(void);
bool AppEvent_Send(const app_event_t *event);
bool AppEvent_SendKey(char key);
bool AppEvent_Post(app_event_type_t type);
bool FSM_Task_Start(void);

