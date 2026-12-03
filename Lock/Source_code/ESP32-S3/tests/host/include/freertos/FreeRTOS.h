#pragma once
#include <stdint.h>

typedef uint32_t TickType_t;
typedef uint32_t BaseType_t;
typedef void *QueueHandle_t;
typedef void *EventGroupHandle_t;
typedef struct { uint32_t value; } portMUX_TYPE;

#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(milliseconds) ((TickType_t)(milliseconds))
#define portMUX_INITIALIZER_UNLOCKED {0}
#define portENTER_CRITICAL(mutex) ((void)(mutex))
#define portEXIT_CRITICAL(mutex) ((void)(mutex))
#define BIT0 (1U << 0)
