#pragma once

#include "esp_err.h"
#include <stdbool.h>

void Servo_Init(void);
bool Servo_Ready(void);
esp_err_t Servo_Open(void);
esp_err_t Servo_Close(void);
