#include "usb_face.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "human_face_detect.hpp"
#include "human_face_recognition.hpp"
#include "nvs_flash.h"
extern "C" {
#include "app_event.h"
#include "lock_store.h"
}

namespace {
constexpr int WIDTH = 320, HEIGHT = 240;
constexpr unsigned CAPACITY = 32, MAX_DIMS = 512;
constexpr float MATCH = 0.65f;
constexpr int64_t MAX_FRAME_AGE_US = 2000000;
constexpr char DB[] = "usb_face_db";
constexpr char TAG[] = "usb_face";

struct Feature {
    float values[MAX_DIMS];
    size_t dims;
};
enum class Action { automatic, verify, enroll, remove };
struct Request { Action action; uint16_t id; int64_t since; };
struct Reply { esp_err_t status; uint16_t id; };
struct Frame { int64_t time; uint32_t stream; };

// The worker exclusively owns the models, templates and NVS handle. A single
// PSRAM image changes hands using free_image -> frames -> free_image.
nvs_handle_t db;
Feature *templates;
uint16_t *image_data;
QueueHandle_t requests, replies, frames;
SemaphoreHandle_t free_image;
std::atomic<bool> ready{false}, want_image{false};
std::atomic<uint32_t> stream{0};
unsigned count;

float similarity(const float *a, const float *b, size_t dims)
{
    float sum = 0;
    for (size_t i = 0; i < dims; ++i) sum += a[i] * b[i];
    return sum;
}

bool normalized(const float *data, size_t dims)
{
    if (!data || !dims || dims > MAX_DIMS) return false;
    float norm = similarity(data, data, dims);
    return std::isfinite(norm) && std::fabs(norm - 1.f) < 0.02f;
}

void key_for(unsigned id, char (&key)[8]) { snprintf(key, sizeof(key), "f%02u", id); }

esp_err_t read_templates()
{
    // This namespace is specific to the MFN S8 v1 embedding space.
    esp_err_t err = nvs_flash_init_partition(DB);
    if (err != ESP_OK) return err;
    err = nvs_open_from_partition(DB, "mfn_s8_v1", NVS_READWRITE, &db);
    if (err != ESP_OK) return err;
    for (unsigned i = 0; i < CAPACITY; ++i) {
        char key[8];
        key_for(i + 1, key);
        Feature &f = templates[i];
        size_t size = sizeof(f.values);
        err = nvs_get_blob(db, key, f.values, &size);
        if (err == ESP_ERR_NVS_NOT_FOUND) continue;
        if (err != ESP_OK) return err;
        f.dims = size / sizeof(float);
        if (size % sizeof(float) || !normalized(f.values, f.dims)) return ESP_ERR_INVALID_RESPONSE;
        ++count;
    }
    return ESP_OK;
}

uint16_t identify(const float *values, size_t dims)
{
    uint16_t id = 0;
    for (unsigned i = 0; i < CAPACITY; ++i) {
        const Feature &f = templates[i];
        if (f.dims != dims || similarity(f.values, values, dims) < MATCH) continue;
        if (id) return 0; // Several identities meet the threshold.
        id = i + 1;
    }
    return id;
}

Reply save(const float *values, size_t dims)
{
    for (unsigned i = 0; i < CAPACITY; ++i) {
        Feature &f = templates[i];
        if (f.dims || lock_face_allowed(i + 1)) continue;
        char key[8];
        key_for(i + 1, key);
        esp_err_t err = nvs_set_blob(db, key, values, dims * sizeof(float));
        if (err == ESP_OK) err = nvs_commit(db);
        if (err != ESP_OK) return {err, 0};
        memcpy(f.values, values, dims * sizeof(float));
        f.dims = dims;
        ++count;
        return {ESP_OK, static_cast<uint16_t>(i + 1)};
    }
    return {ESP_ERR_NO_MEM, 0};
}

esp_err_t remove_template(uint16_t id)
{
    if (!id || id > CAPACITY || !templates[id - 1].dims) return ESP_ERR_NOT_FOUND;
    char key[8];
    key_for(id, key);
    esp_err_t err = nvs_erase_key(db, key);
    if (err == ESP_OK) err = nvs_commit(db);
    if (err == ESP_OK) {
        memset(&templates[id - 1], 0, sizeof(Feature));
        --count;
    }
    return err;
}

struct Sequence {
    int64_t first = 0;
    uint32_t generation = 0;
    uint16_t id = 0;
    Feature sample{};
    bool continues(const Frame &f) const {
        return first && generation == f.stream && f.time > first && f.time - first <= MAX_FRAME_AGE_US;
    }
};

bool fresh(const Frame &f)
{
    return stream.load() == f.stream && esp_timer_get_time() - f.time <= MAX_FRAME_AGE_US;
}

void worker(void *)
{
    HumanFaceDetect detector;
    HumanFaceFeat extractor;
    dl::image::img_t image{image_data, WIDTH, HEIGHT, dl::image::DL_IMAGE_PIX_TYPE_RGB565BE};
    Sequence seq;
    Request req{Action::automatic, 0, 0};
    bool held = false;
    int64_t empty_since = 0;
    uint32_t last_stream = 0;
    auto finish = [&](Reply result) {
        xQueueSend(replies, &result, portMAX_DELAY);
        req.action = Action::automatic;
        seq.first = 0;
        held = true;
        empty_since = 0;
    };
    for (;;) {
        if (req.action == Action::automatic && xQueueReceive(requests, &req, 0) == pdTRUE) {
            seq.first = 0;
            if (req.action == Action::remove) finish({remove_template(req.id), req.id});
        }
        if (req.action != Action::automatic && esp_timer_get_time() - req.since >= 10000000LL)
            finish({ESP_ERR_TIMEOUT, 0});

        want_image.store(count || req.action == Action::enroll);
        Frame frame;
        if (xQueueReceive(frames, &frame, pdMS_TO_TICKS(100)) != pdTRUE) continue;
        // Release even on a stale frame, ambiguous detection or inference failure.
        struct Release { ~Release() { xSemaphoreGive(free_image); } } release;
        if (frame.stream != last_stream) {
            last_stream = frame.stream;
            seq.first = empty_since = 0;
        }
        if (!fresh(frame) || (req.action != Action::automatic && frame.time < req.since)) continue;
        if (!want_image.load()) continue;
        const auto &faces = detector.run(image);
        if (faces.empty()) {
            seq.first = 0;
            if (!empty_since) empty_since = frame.time;
            if (frame.time - empty_since >= 700000) held = false;
            continue;
        }
        empty_since = 0;
        if (faces.size() != 1 || faces.front().keypoint.size() != 10 ||
            (req.action == Action::automatic && held)) {
            seq.first = 0;
            continue;
        }
        auto *tensor = extractor.run(image, faces.front().keypoint);
        auto *values = tensor ? tensor->get_element_ptr<float>() : nullptr;
        size_t dims = tensor ? tensor->get_size() : 0;
        if (!fresh(frame) || !normalized(values, dims)) { seq.first = 0; continue; }
        if (req.action != Action::automatic && esp_timer_get_time() - req.since >= 10000000LL) {
            finish({ESP_ERR_TIMEOUT, 0});
            continue;
        }
        if (req.action == Action::enroll) {
            if (seq.continues(frame) && seq.sample.dims == dims &&
                similarity(seq.sample.values, values, dims) >= MATCH) {
                finish(save(values, dims));
            } else {
                memcpy(seq.sample.values, values, dims * sizeof(float));
                seq.sample.dims = dims;
                seq.first = frame.time;
                seq.generation = frame.stream;
            }
            continue;
        }
        uint16_t id = identify(values, dims);
        if (!id) { seq.first = 0; continue; }
        if (id == seq.id && seq.continues(frame)) {
            if (req.action == Action::verify) {
                finish({ESP_OK, id});
            } else {
                app_event_t event{};
                event.type = EVT_FACE_MATCH;
                event.id = id;
                event.status = ESP_OK;
                event.token = frame.stream;
                event.observed_at = seq.first;
                if (AppEvent_Send(&event)) held = true;
                seq.first = 0;
            }
        } else {
            seq.id = id;
            seq.first = frame.time;
            seq.generation = frame.stream;
        }
    }
}

esp_err_t request(Action action, uint16_t *id)
{
    if (!id) return ESP_ERR_INVALID_ARG;
    if (!ready.load()) return ESP_ERR_INVALID_STATE;
    Request req{action, action == Action::remove ? *id : uint16_t{0}, esp_timer_get_time()};
    if (xQueueSend(requests, &req, 0) != pdTRUE) return ESP_ERR_INVALID_STATE;
    Reply reply;
    xQueueReceive(replies, &reply, portMAX_DELAY);
    if (reply.status == ESP_OK) *id = reply.id;
    return reply.status;
}
} // namespace

esp_err_t usb_face_start(void)
{
    templates = static_cast<Feature *>(heap_caps_calloc(CAPACITY, sizeof(Feature), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    image_data = static_cast<uint16_t *>(heap_caps_malloc(WIDTH * HEIGHT * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    frames = xQueueCreate(1, sizeof(Frame));
    requests = xQueueCreate(1, sizeof(Request));
    replies = xQueueCreate(1, sizeof(Reply));
    free_image = xSemaphoreCreateBinary();
    esp_err_t err = ESP_ERR_NO_MEM;
    if (templates && image_data && frames && requests && replies && free_image) {
        err = read_templates();
        if (err == ESP_OK) {
            xSemaphoreGive(free_image);
            if (xTaskCreate(worker, "usb_face", 12288, nullptr, 3, nullptr) == pdPASS) {
                ready.store(true);
                ESP_LOGI(TAG, "USB face worker ready; %u stored template(s)", count);
                return ESP_OK;
            }
            err = ESP_ERR_NO_MEM;
        }
    }
    if (db) nvs_close(db);
    if (free_image) vSemaphoreDelete(free_image);
    if (replies) vQueueDelete(replies);
    if (requests) vQueueDelete(requests);
    if (frames) vQueueDelete(frames);
    heap_caps_free(image_data);
    heap_caps_free(templates);
    return err;
}

void usb_face_stream_ended(void) { ++stream; }
uint32_t usb_face_stream_generation(void) { return stream.load(); }
void usb_face_publish(const uint16_t *pixels, int64_t captured, uint32_t generation)
{
    if (!ready.load() || !want_image.load() || generation != stream.load() ||
        xSemaphoreTake(free_image, 0) != pdTRUE) return;
    memcpy(image_data, pixels, WIDTH * HEIGHT * sizeof(uint16_t));
    Frame frame{captured, generation};
    if (!xQueueSend(frames, &frame, 0)) xSemaphoreGive(free_image);
}
esp_err_t usb_face_verify(uint16_t *id) { return request(Action::verify, id); }
esp_err_t usb_face_enroll(uint16_t *id) { return request(Action::enroll, id); }
esp_err_t usb_face_delete(uint16_t id) { return request(Action::remove, &id); }
