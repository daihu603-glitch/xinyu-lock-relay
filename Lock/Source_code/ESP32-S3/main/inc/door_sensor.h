#pragma once

#include <stdint.h>

// 0 unknown, 1 closed, 2 open.
uint8_t door_sensor_state(void);
void door_sensor_start(void);
