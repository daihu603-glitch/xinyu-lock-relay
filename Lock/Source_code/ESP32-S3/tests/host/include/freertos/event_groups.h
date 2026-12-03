#pragma once
#include "freertos/FreeRTOS.h"

EventGroupHandle_t xEventGroupCreate(void);
uint32_t xEventGroupWaitBits(EventGroupHandle_t group, uint32_t bits, BaseType_t clear, BaseType_t all, TickType_t wait);
uint32_t xEventGroupSetBits(EventGroupHandle_t group, uint32_t bits);
uint32_t xEventGroupClearBits(EventGroupHandle_t group, uint32_t bits);
uint32_t xEventGroupGetBits(EventGroupHandle_t group);
void vEventGroupDelete(EventGroupHandle_t group);
