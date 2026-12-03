#include "app_event.h"
#include "app_fsm.h"
#include "biometric.h"
#include "buzzer.h"
#include "cloud.h"
#include "camera_preview.h"
#include "door_sensor.h"
#include "esp_log.h"
#include "esp_system.h"
#include "keypad.h"
#include "lock_ota.h"
#include "lock_store.h"
#include "lvgl_app.h"
#include "o1st7789.h"
#include "rfid_app.h"
#include "servo.h"
#include "syn6288.h"
#include "ui.h"
#include "vibration.h"

static const char *TAG = "LOCK";

void app_main(void)
{
    const esp_reset_reason_t reset = esp_reset_reason();
    if (reset == ESP_RST_BROWNOUT) ESP_LOGW(TAG, "Previous reset: brownout");
    else ESP_LOGI(TAG, "Reset reason: %d", reset);

    esp_lcd_panel_io_handle_t lcd_io;
    esp_lcd_panel_handle_t lcd_panel;
    lcd_init(&lcd_io, &lcd_panel);
    if (lvgl_ui_init(lcd_io, lcd_panel) != ESP_OK) {
        lock_ota_boot_check(false);
        return;
    }

    Servo_Init();
    Buzzer_Init();
    esp_err_t voice = Syn6288_Init();
    if (voice != ESP_OK) ESP_LOGW(TAG, "Voice unavailable: %s", esp_err_to_name(voice));

    esp_err_t storage = lock_store_init();
    if (storage != ESP_OK) ESP_LOGE(TAG, "Storage: %s", esp_err_to_name(storage));
    FSM_Init();
    lcd_enable_backlight();

    // Start the event consumer before enabling external event sources.
    if (!AppEvent_Init() || !FSM_Task_Start()) {
        lock_ota_boot_check(false);
        UI_Message("SYSTEM ERROR", "Restart required");
        return;
    }

    esp_err_t preview = camera_preview_start();
    if (preview != ESP_OK) ESP_LOGW(TAG, "Camera preview unavailable: %s", esp_err_to_name(preview));
    biometric_start();
    door_sensor_start();
    Keypad_Start();
    Vibration_Start();
    Rfid_Start();
    if (!Cloud_Start(storage == ESP_OK && Servo_Ready())) {
        ESP_LOGE(TAG, "Wi-Fi task initialization failed");
        lock_ota_boot_check(false);
    }
}
