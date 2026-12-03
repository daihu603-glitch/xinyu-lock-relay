#include <assert.h>
#include <stdio.h>
#include "camera_geometry.h"

int main(void)
{
    uint8_t scale = 99;
    uint16_t x = 99, y = 99;
    assert(camera_fit(320, 240, &scale, &x, &y) && scale == 0 && x == 0 && y == 0);
    assert(camera_fit(640, 480, &scale, &x, &y) && scale == 1 && x == 0 && y == 0);
    assert(camera_fit(160, 120, &scale, &x, &y) && scale == 0 && x == 80 && y == 60);
    assert(camera_fit(641, 481, &scale, &x, &y) && scale == 2 && x == 79 && y == 59);
    assert(!camera_fit(0, 240, &scale, &x, &y));
    assert(!camera_fit(320, 0, &scale, &x, &y));
    assert(!camera_fit(8192, 8192, &scale, &x, &y));
    assert(!camera_fit(UINT32_MAX, UINT32_MAX, &scale, &x, &y));
    assert(!camera_fit(320, 240, NULL, &x, &y));
    assert(camera_rgb565_be(255, 0, 0) == 0x00f8);
    assert(camera_rgb565_be(0, 255, 0) == 0xe007);
    assert(camera_rgb565_be(0, 0, 255) == 0x1f00);
    assert(camera_rgb565_be(0, 0, 0) == 0);
    assert(camera_rgb565_be(255, 255, 255) == 0xffff);
    puts("camera geometry: 14 checks passed");
    return 0;
}
