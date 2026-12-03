#include "lock_action.h"
#include "ui.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "servo.h"
#include "buzzer.h"
#include "syn6288.h"
#include "tts_text.h"
#include "esp_log.h"

esp_err_t Lock_Open(void)
{
    esp_err_t error = Servo_Open();
    if (error != ESP_OK) {
        ESP_LOGE("LOCK", "Servo open: %s", esp_err_to_name(error));
        return error;
    }

    UI_Unlock();
    Beep_Pwm(2500, 120);
    Syn6288_PlayText((const char *)TTS_UNLOCK);
    vTaskDelay(pdMS_TO_TICKS(3000));
    error = Servo_Close();
    if (error != ESP_OK) ESP_LOGE("LOCK", "Servo close: %s", esp_err_to_name(error));
    return error;
}

void Lock_WrongPassword(void)
{
    Syn6288_PlayText((const char *)TTS_WRONG);
}
