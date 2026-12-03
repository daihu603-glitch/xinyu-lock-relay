#pragma once
#include <stdbool.h>
#include <stdint.h>

/** Fit JPEG power-of-two decoder output into the preview without writing outside it. */
static inline bool camera_fit(uint32_t width, uint32_t height, uint8_t *scale,
                              uint16_t *offset_x, uint16_t *offset_y)
{
    if (!width || !height || !scale || !offset_x || !offset_y) return false;
    for (uint8_t candidate = 0; candidate <= 3; ++candidate) {
        uint32_t factor = 1U << candidate;
        uint32_t w = width / factor + (width % factor != 0);
        uint32_t h = height / factor + (height % factor != 0);
        if (w <= 320U && h <= 240U) {
            *scale = candidate;
            *offset_x = (uint16_t)((320U - w) / 2U);
            *offset_y = (uint16_t)((240U - h) / 2U);
            return true;
        }
    }
    return false;
}

/** Store SPI RGB565 high-byte-first on the ESP32's little-endian CPU. */
static inline uint16_t camera_rgb565_be(uint8_t red, uint8_t green, uint8_t blue)
{
    uint16_t color = ((uint16_t)(red & 0xf8U) << 8) |
                     ((uint16_t)(green & 0xfcU) << 3) | (blue >> 3);
    return (uint16_t)((color << 8) | (color >> 8));
}
