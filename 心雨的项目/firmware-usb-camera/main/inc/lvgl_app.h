#pragma once

#include "esp_err.h"
#include "esp_lcd_types.h"

esp_err_t lvgl_ui_init(esp_lcd_panel_io_handle_t io, esp_lcd_panel_handle_t panel);
