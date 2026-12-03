#pragma once

#include "esp_lcd_types.h"

#define LCD_DRAW_ROWS 20

void lcd_init(esp_lcd_panel_io_handle_t *io, esp_lcd_panel_handle_t *panel);
void lcd_enable_backlight(void);
