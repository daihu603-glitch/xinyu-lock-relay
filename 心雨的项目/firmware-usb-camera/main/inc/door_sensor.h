#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// 0 unknown, 1 closed, 2 open.
#define DOOR_OPEN_TOO_LONG 3
uint8_t door_sensor_state(void);
bool door_sensor_ajar(void);
bool door_sensor_enabled(void);
esp_err_t door_sensor_set_enabled(bool enabled);
void door_sensor_start(void);
