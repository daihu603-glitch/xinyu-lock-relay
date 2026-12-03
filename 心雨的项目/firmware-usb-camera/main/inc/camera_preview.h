#pragma once
#include "esp_err.h"

/** Start the independent UVC/MJPEG preview. Failure does not authorize or open the lock. */
esp_err_t camera_preview_start(void);
