#pragma once
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif
esp_err_t usb_face_start(void);
void usb_face_stream_ended(void);
uint32_t usb_face_stream_generation(void);
void usb_face_publish(const uint16_t *rgb565be, int64_t captured_at, uint32_t generation);
/* Synchronous operations called only by the serialized biometric worker. */
esp_err_t usb_face_verify(uint16_t *id);
esp_err_t usb_face_enroll(uint16_t *id);
esp_err_t usb_face_delete(uint16_t id);
#ifdef __cplusplus
}
#endif
