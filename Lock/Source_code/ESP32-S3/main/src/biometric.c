#include "biometric.h"
#include "app_event.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fm225.h"
#include "fpm383c.h"
#include "freertos/task.h"

typedef struct {
    biometric_op_t op;
    uint16_t id;
    uint32_t token;
} biometric_request_t;

static QueueHandle_t s_requests;
static const char *TAG = "biometric";

static esp_err_t verify_finger(uint16_t *id)
{
    int64_t deadline = esp_timer_get_time() + 8000000LL;
    do {
        bool present;
        esp_err_t err = fpm383c_finger_present(&present);
        if (err != ESP_OK) return err;
        if (present) {
            fpm383c_match_result_t result;
            err = fpm383c_match_sync(&result, 10000);
            if (err == ESP_OK) *id = result.match_id;
            return err;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    } while (esp_timer_get_time() < deadline);
    return ESP_ERR_TIMEOUT;
}

static esp_err_t run_request(biometric_request_t *req, esp_err_t fp, esp_err_t face)
{
    esp_err_t ready = req->op <= BIO_FINGER_DELETE ? fp : face;
    if (ready != ESP_OK) return ready;
    switch (req->op) {
        case BIO_FINGER_VERIFY: return verify_finger(&req->id);
        case BIO_FINGER_ENROLL: return fpm383c_enroll(&req->id);
        case BIO_FINGER_DELETE: return fpm383c_delete(req->id);
        case BIO_FACE_VERIFY: return fm225_verify(&req->id);
        case BIO_FACE_ENROLL: return fm225_enroll(&req->id);
        case BIO_FACE_DELETE: return fm225_delete(req->id);
    }
    return ESP_ERR_INVALID_ARG;
}

static void biometric_task(void *arg)
{
    (void)arg;
    esp_err_t fp = fpm383c_init();
    esp_err_t face = fm225_init();
    biometric_request_t req;
    while (xQueueReceive(s_requests, &req, portMAX_DELAY) == pdTRUE) {
        esp_err_t status = run_request(&req, fp, face);
        if (status != ESP_OK) ESP_LOGW(TAG, "operation %d: %s", req.op, esp_err_to_name(status));
        const app_event_t event = {
            .type = EVT_BIOMETRIC, .token = req.token, .id = req.id, .status = status,
        };
        while (!AppEvent_Send(&event)) vTaskDelay(pdMS_TO_TICKS(20));
    }
    vTaskDelete(NULL);
}

void biometric_start(void)
{
    s_requests = xQueueCreate(1, sizeof(biometric_request_t));
    if (s_requests && xTaskCreate(biometric_task, "biometric", 4096, NULL, 5, NULL) != pdPASS) {
        vQueueDelete(s_requests);
        s_requests = NULL;
    }
}

bool biometric_request(biometric_op_t op, uint16_t id, uint32_t token)
{
    const biometric_request_t req = {.op = op, .id = id, .token = token};
    return s_requests && xQueueSend(s_requests, &req, 0) == pdTRUE;
}

