#include "biometric.h"
#include "sdkconfig.h"
#include "app_event.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fm225.h"
#include "fpm383c.h"
#include "lock_diag.h"
#include "freertos/task.h"
#if CONFIG_LOCK_USB_CAMERA
#include "usb_face.h"
#endif

typedef struct {
    biometric_op_t op;
    uint16_t id;
    uint32_t token;
} biometric_request_t;

static QueueHandle_t s_requests;
static const char *TAG = "biometric";

// Two consecutive empty samples rearm automatic verification after a touch.
#define FINGER_RELEASE_SAMPLES 2U

static esp_err_t poll_finger_touch(unsigned *release_samples)
{
    bool present;
    esp_err_t err = fpm383c_finger_present(&present);
    lock_diag_mark(DIAG_FINGER_LINK, err == ESP_OK);
    if (err == ESP_OK && !present) {
        if (*release_samples < FINGER_RELEASE_SAMPLES) ++*release_samples;
    } else if (*release_samples < FINGER_RELEASE_SAMPLES) {
        *release_samples = 0;
    } else if (err == ESP_OK && AppEvent_Post(EVT_FINGER_TOUCH)) {
        *release_samples = 0;
    }
    return err;
}

static esp_err_t verify_finger(uint16_t *id)
{
    int64_t deadline = esp_timer_get_time() + 8000000LL;
    do {
        bool present;
        esp_err_t err = fpm383c_finger_present(&present);
        lock_diag_mark(DIAG_FINGER_LINK, err == ESP_OK);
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
#if CONFIG_LOCK_USB_CAMERA
        case BIO_FACE_VERIFY: return usb_face_verify(&req->id);
        case BIO_FACE_ENROLL: return usb_face_enroll(&req->id);
        case BIO_FACE_DELETE: return usb_face_delete(req->id);
#else
        case BIO_FACE_VERIFY: return fm225_verify(&req->id);
        case BIO_FACE_ENROLL: return fm225_enroll(&req->id);
        case BIO_FACE_DELETE: return fm225_delete(req->id);
#endif
    }
    return ESP_ERR_INVALID_ARG;
}

static void biometric_task(void *arg)
{
    (void)arg;
    esp_err_t fp = fpm383c_init();
    if (fp == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(250));
        esp_err_t heartbeat = fpm383c_heartbeat();
        ESP_LOGI(TAG, "FPM383C startup heartbeat: %s; TX=GPIO15 RX=GPIO16 baud=%d",
                 esp_err_to_name(heartbeat), FPM383C_BAUD);
        // A missing module at boot must not permanently disable a later retry.
    }
#if CONFIG_LOCK_USB_CAMERA
    // Each request checks the USB face engine's current camera/model state.
    esp_err_t face = ESP_OK;
#else
    esp_err_t face = fm225_init();
#endif
    biometric_request_t req;
    unsigned release_samples = FINGER_RELEASE_SAMPLES;
    TickType_t wait = fp == ESP_OK ? pdMS_TO_TICKS(200) : portMAX_DELAY;
    for (;;) {
        if (xQueueReceive(s_requests, &req, wait) != pdTRUE) {
            if (fp == ESP_OK) {
                esp_err_t poll = poll_finger_touch(&release_samples);
                wait = pdMS_TO_TICKS(poll == ESP_OK ? 200 : 2000);
            }
            continue;
        }
        if (req.op == BIO_FINGER_VERIFY || req.op == BIO_FINGER_ENROLL) {
            release_samples = 0;
        }
        esp_err_t status = run_request(&req, fp, face);
        if (status != ESP_OK) ESP_LOGW(TAG, "operation %d: %s", req.op, esp_err_to_name(status));
        const app_event_t event = {
            .type = EVT_BIOMETRIC, .token = req.token, .id = req.id, .status = status,
        };
        while (!AppEvent_Send(&event)) vTaskDelay(pdMS_TO_TICKS(20));
    }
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

