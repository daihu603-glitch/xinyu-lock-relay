#include "servo.h"
#include "pins.h"
#include "iot_servo.h"
#include "esp_log.h"

static servo_handle_t s_servo;
static bool s_servo_ready;

bool Servo_Ready(void) { return s_servo_ready; }

void Servo_Init(void)
{
    servo_config_t config = SERVO_CONFIG_DEFAULT(
        LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, LEDC_CHANNEL_0, SERVO_GPIO);
    esp_err_t error = iot_servo_new(&config, &s_servo);
    if (error == ESP_OK) error = Servo_Close();
    s_servo_ready = error == ESP_OK;
    if (error != ESP_OK) ESP_LOGE("SERVO", "Initialization: %s", esp_err_to_name(error));
}

esp_err_t Servo_Open(void)
{
    return s_servo ? iot_servo_write_angle(s_servo, 90) : ESP_ERR_INVALID_STATE;
}

esp_err_t Servo_Close(void)
{
    return s_servo ? iot_servo_write_angle(s_servo, 0) : ESP_ERR_INVALID_STATE;
}
