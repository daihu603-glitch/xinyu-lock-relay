#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { DIAG_FINGER_LINK, DIAG_RFID_READER, DIAG_CAMERA_FRAME, DIAG_COUNT } lock_diag_item_t;

void lock_diag_mark(lock_diag_item_t item, bool observed);
uint32_t lock_diag_snapshot(void);
