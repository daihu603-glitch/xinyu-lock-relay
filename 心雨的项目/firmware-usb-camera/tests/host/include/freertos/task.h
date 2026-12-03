#pragma once
#include "freertos/FreeRTOS.h"

typedef void (*TaskFunction_t)(void *arg);

void vTaskDelay(TickType_t ticks);
void vTaskDelete(void *task);
BaseType_t xTaskCreate(TaskFunction_t function, const char *name, unsigned stack, void *arg, unsigned priority, void *task);
