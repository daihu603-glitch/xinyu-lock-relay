#pragma once
#include <stdint.h>
#include "esp_err.h"

esp_err_t fm225_init(void);
esp_err_t fm225_verify(uint16_t *id);
esp_err_t fm225_enroll(uint16_t *id);
esp_err_t fm225_delete(uint16_t id);

