#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    BIO_FINGER_VERIFY, BIO_FINGER_ENROLL, BIO_FINGER_DELETE,
    BIO_FACE_VERIFY, BIO_FACE_ENROLL, BIO_FACE_DELETE
} biometric_op_t;

void biometric_start(void);
bool biometric_request(biometric_op_t op, uint16_t id, uint32_t token);

