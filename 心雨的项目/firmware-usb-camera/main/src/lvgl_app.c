#include "lvgl_app.h"
#include "o1st7789.h"
#include "pins.h"

#include "esp_check.h"
#include "esp_lvgl_port.h"

static const char *TAG = "lvgl_app";

esp_err_t lvgl_ui_init(esp_lcd_panel_io_handle_t io, esp_lcd_panel_handle_t panel)
{
    const lvgl_port_cfg_t port = {
        .task_priority = 4,
        .task_stack = 4096,
        .task_affinity = -1,
        .task_max_sleep_ms = 500,
        .timer_period_ms = 5,
    };
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port), TAG, "LVGL port initialization failed");

    const lvgl_port_display_cfg_t display = {
        .io_handle = io,
        .panel_handle = panel,
        .buffer_size = LCD_H_RES * LCD_DRAW_ROWS,
        .double_buffer = true,
        .hres = LCD_H_RES,
        .vres = LCD_V_RES,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags = {
            .buff_dma = true,
            .swap_bytes = true,
        },
    };
    if (!lvgl_port_add_disp(&display)) {
        lvgl_port_deinit();
        ESP_LOGE(TAG, "LCD registration failed");
        return ESP_FAIL;
    }
    return ESP_OK;
}
