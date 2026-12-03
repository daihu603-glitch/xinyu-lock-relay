#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include "../../main/src/biometric.c"

enum step { UP, DOWN, UART_ERROR, QUEUE_FULL, ENROLL, VERIFY };
static const struct { enum step input; unsigned notifications; } sequence[] = {
    {UP, 0}, {QUEUE_FULL, 0}, {DOWN, 1}, {DOWN, 1},
    {UP, 1}, {UART_ERROR, 1}, {UP, 1}, {DOWN, 1},
    {UP, 1}, {UP, 1}, {DOWN, 2},
    {UP, 2}, {UP, 2}, {ENROLL, 2}, {DOWN, 2},
    {UP, 2}, {UP, 2}, {VERIFY, 2}, {DOWN, 2},
    {UP, 2}, {UP, 2}, {DOWN, 3},
};
static unsigned next, current, notifications, completions;
static jmp_buf done;

BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t wait)
{
    if (next > 0) {
        assert(notifications == sequence[current].notifications);
        if (sequence[current].input == UART_ERROR) assert(wait >= 1000);
    }
    if (next == sizeof(sequence) / sizeof(sequence[0])) longjmp(done, 1);
    current = next++;
    enum step input = sequence[current].input;
    if (input != ENROLL && input != VERIFY) return pdFALSE;
    *(biometric_request_t *)item = (biometric_request_t){
        .op = input == ENROLL ? BIO_FINGER_ENROLL : BIO_FINGER_VERIFY, .token = current,
    };
    return pdTRUE;
}

bool AppEvent_Post(app_event_type_t type)
{
    assert(type == EVT_FINGER_TOUCH);
    if (sequence[current].input == QUEUE_FULL) return false;
    assert(sequence[current].input == DOWN);
    ++notifications;
    return true;
}

bool AppEvent_Send(const app_event_t *event)
{
    assert(event->type == EVT_BIOMETRIC && event->token == current);
    assert(event->status == ESP_OK && event->id == 7);
    ++completions;
    return true;
}

esp_err_t fpm383c_finger_present(bool *present)
{
    enum step input = sequence[current].input;
    if (input == UART_ERROR) return ESP_ERR_TIMEOUT;
    *present = input != UP;
    return ESP_OK;
}
esp_err_t fpm383c_enroll(uint16_t *id) { *id = 7; return ESP_OK; }
esp_err_t fpm383c_match_sync(fpm383c_match_result_t *result, uint32_t timeout_ms)
{
    assert(sequence[current].input == VERIFY);
    result->match_id = 7;
    return ESP_OK;
}
esp_err_t fpm383c_init(void) { return ESP_OK; }
esp_err_t fpm383c_heartbeat(void) { return ESP_OK; }
esp_err_t fpm383c_delete(uint16_t id) { return ESP_ERR_NOT_SUPPORTED; }
#if CONFIG_LOCK_USB_CAMERA
esp_err_t usb_face_verify(uint16_t *id) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t usb_face_enroll(uint16_t *id) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t usb_face_delete(uint16_t id) { return ESP_ERR_NOT_SUPPORTED; }
#else
esp_err_t fm225_init(void) { return ESP_OK; }
esp_err_t fm225_verify(uint16_t *id) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t fm225_enroll(uint16_t *id) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t fm225_delete(uint16_t id) { return ESP_ERR_NOT_SUPPORTED; }
#endif
int64_t esp_timer_get_time(void) { return 0; }
void vTaskDelay(TickType_t wait) {}
BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, unsigned stack, void *arg,
                      unsigned priority, void *task) { return pdPASS; }
QueueHandle_t xQueueCreate(unsigned length, unsigned size) { return NULL; }
void vQueueDelete(QueueHandle_t queue) {}
BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t wait) { return pdTRUE; }

int main(void)
{
    if (setjmp(done) == 0) biometric_task(NULL);
    assert(completions == 2 && notifications == 3);
    puts("finger touch: hold, release, manual operations, UART and queue failures passed");
    return 0;
}
