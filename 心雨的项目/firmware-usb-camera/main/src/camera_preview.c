#include "camera_preview.h"
#include "sdkconfig.h"

#if CONFIG_LOCK_USB_CAMERA
#if !CONFIG_ESP_CONSOLE_UART_DEFAULT
#error "USB camera requires the default UART0 console on GPIO43/44, not USB Serial/JTAG"
#endif
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#ifdef LOCK_CAMERA_HOST_TEST
#include "camera_test_platform.h"
#else
#include "pins.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "esp32s3/rom/tjpgd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "usb/uvc_host.h"
#endif
#include "camera_geometry.h"
#ifndef LOCK_CAMERA_HOST_TEST
#include "usb_face.h"
#include "lock_diag.h"
#endif

#define VIEW_WIDTH 320U
#define VIEW_HEIGHT 240U
#define STRIP_ROWS 4U
#define JPEG_CAPACITY (128U * 1024U)
#define JPEG_WORK_SIZE 8192U
#define FRAME_TIMEOUT_US 5000000LL

static const char *const TAG = "camera";
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_panel_io_handle_t s_panel_io;
static SemaphoreHandle_t s_draw_done, s_frame_lock;
static SemaphoreHandle_t s_host_stopped;
static QueueHandle_t s_frames;
static uint8_t *s_jpeg, *s_strip, *s_work;
static uint16_t *s_pixels;
static size_t s_jpeg_size;
#ifndef LOCK_CAMERA_HOST_TEST
static int64_t s_captured_at;
static uint32_t s_capture_generation;
#endif
static atomic_bool s_disconnected;
static atomic_bool s_host_stop;
static atomic_bool s_started;
static bool s_display_fault;

typedef struct {
    size_t offset;
    uint16_t x, y;
} jpeg_input_t;

/* Compact original 5x7 status alphabet; column bits run from top to bottom. */
static const uint8_t s_font[][5] = {
    {0,0,0,0,0}, {0x7e,0x11,0x11,0x11,0x7e}, {0x7f,0x49,0x49,0x49,0x36},
    {0x3e,0x41,0x41,0x41,0x22}, {0x7f,0x41,0x41,0x22,0x1c},
    {0x7f,0x49,0x49,0x49,0x41}, {0x7f,0x09,0x09,0x09,0x01},
    {0x3e,0x41,0x49,0x49,0x7a}, {0x7f,0x08,0x08,0x08,0x7f},
    {0,0x41,0x7f,0x41,0}, {0x20,0x40,0x41,0x3f,0x01},
    {0x7f,0x08,0x14,0x22,0x41}, {0x7f,0x40,0x40,0x40,0x40},
    {0x7f,0x02,0x0c,0x02,0x7f}, {0x7f,0x04,0x08,0x10,0x7f},
    {0x3e,0x41,0x41,0x41,0x3e}, {0x7f,0x09,0x09,0x09,0x06},
    {0x3e,0x41,0x51,0x21,0x5e}, {0x7f,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7f,0x01,0x01},
    {0x3f,0x40,0x40,0x40,0x3f}, {0x1f,0x20,0x40,0x20,0x1f},
    {0x3f,0x40,0x38,0x40,0x3f}, {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43},
};

static void label(const char *text, uint16_t x, uint16_t y)
{
    for (; *text && x + 10U < VIEW_WIDTH; ++text, x += 12U) {
        uint8_t glyph = (*text >= 'A' && *text <= 'Z') ? (uint8_t)(*text - 'A' + 1) : 0;
        for (uint16_t col = 0; col < 5U; ++col) {
            for (uint16_t row = 0; row < 7U; ++row) {
                if (!(s_font[glyph][col] & (1U << row))) continue;
                for (uint16_t dy = 0; dy < 2U; ++dy) {
                    for (uint16_t dx = 0; dx < 2U; ++dx) {
                        uint16_t py = y + 2U * row + dy;
                        if (py < VIEW_HEIGHT) s_pixels[py * VIEW_WIDTH + x + 2U * col + dx] = 0xffff;
                    }
                }
            }
        }
    }
}

static bool draw_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event, void *context)
{
    (void)io; (void)event; (void)context;
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(s_draw_done, &wake);
    return wake == pdTRUE;
}

static esp_err_t show_pixels(void)
{
    if (s_display_fault) return ESP_ERR_INVALID_STATE;
    for (uint32_t y = 0; y < VIEW_HEIGHT; y += STRIP_ROWS) {
        /* DMA staging is internal RAM. Never submit a PSRAM frame as a single SPI transfer. */
        memcpy(s_strip, s_pixels + y * VIEW_WIDTH, STRIP_ROWS * VIEW_WIDTH * sizeof(uint16_t));
        esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, 0, y, VIEW_WIDTH, y + STRIP_ROWS, s_strip);
        if (err != ESP_OK || xSemaphoreTake(s_draw_done, pdMS_TO_TICKS(1500)) != pdTRUE) {
            // DMA ownership may still be active: keep staging memory intact and stop drawing.
            s_display_fault = true;
            ESP_LOGE(TAG, "Preview LCD transfer failed; preview stopped, lock services remain active");
            return err == ESP_OK ? ESP_ERR_TIMEOUT : err;
        }
        taskYIELD();
    }
    return ESP_OK;
}

static esp_err_t status_screen(const char *line)
{
    memset(s_pixels, 0, VIEW_WIDTH * VIEW_HEIGHT * sizeof(uint16_t));
    label("USB CAMERA PREVIEW", 16, 60);
    label(line, 16, 110);
    return show_pixels();
}

static esp_err_t panel_start(void)
{
    s_draw_done = xSemaphoreCreateBinary();
    if (!s_draw_done) return ESP_ERR_NO_MEM;
    const esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = PREVIEW_DC, .cs_gpio_num = PREVIEW_CS,
        .pclk_hz = CONFIG_LOCK_PREVIEW_SPI_MHZ * 1000000,
        .lcd_cmd_bits = 8, .lcd_param_bits = 8, .spi_mode = 0, .trans_queue_depth = 1,
        .on_color_trans_done = draw_done,
    };
    esp_err_t err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &io_config, &s_panel_io);
    if (err != ESP_OK) return err;
    const esp_lcd_panel_dev_config_t config = {
        .reset_gpio_num = PREVIEW_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR, .bits_per_pixel = 16,
    };
    if ((err = esp_lcd_new_panel_st7789(s_panel_io, &config, &s_panel)) != ESP_OK ||
        (err = esp_lcd_panel_reset(s_panel)) != ESP_OK ||
        (err = esp_lcd_panel_init(s_panel)) != ESP_OK ||
        (err = esp_lcd_panel_swap_xy(s_panel, true)) != ESP_OK ||
        (err = esp_lcd_panel_mirror(s_panel, CONFIG_LOCK_PREVIEW_MIRROR_X, CONFIG_LOCK_PREVIEW_MIRROR_Y)) != ESP_OK ||
        (err = esp_lcd_panel_invert_color(s_panel, CONFIG_LOCK_PREVIEW_INVERT)) != ESP_OK ||
        (err = esp_lcd_panel_disp_on_off(s_panel, true)) != ESP_OK) return err;
    const gpio_config_t backlight = {
        .mode = GPIO_MODE_OUTPUT, .pin_bit_mask = 1ULL << PREVIEW_BLK,
    };
    if ((err = gpio_config(&backlight)) != ESP_OK) return err;
    return gpio_set_level(PREVIEW_BLK, 1);
}

static UINT jpeg_read(JDEC *decoder, BYTE *buffer, UINT count)
{
    jpeg_input_t *input = decoder->device;
    if (input->offset > s_jpeg_size) return 0;
    size_t remaining = s_jpeg_size - input->offset;
    if (count > remaining) count = (UINT)remaining;
    if (buffer) memcpy(buffer, s_jpeg + input->offset, count);
    input->offset += count;
    return count;
}

static UINT jpeg_write(JDEC *decoder, void *bitmap, JRECT *rect)
{
    const jpeg_input_t *input = decoder->device;
    const uint8_t *rgb = bitmap;
    for (uint32_t y = rect->top; y <= rect->bottom; ++y) {
        for (uint32_t x = rect->left; x <= rect->right; ++x, rgb += 3) {
            if (x + input->x >= VIEW_WIDTH || y + input->y >= VIEW_HEIGHT) return 0;
            s_pixels[(y + input->y) * VIEW_WIDTH + x + input->x] = camera_rgb565_be(rgb[0], rgb[1], rgb[2]);
        }
    }
    return 1;
}

static esp_err_t decode_frame(void)
{
    jpeg_input_t input = {0};
    JDEC decoder;
    JRESULT result = jd_prepare(&decoder, jpeg_read, s_work, JPEG_WORK_SIZE, &input);
    if (result != JDR_OK) return ESP_ERR_INVALID_RESPONSE;
    uint8_t scale;
    if (!camera_fit(decoder.width, decoder.height, &scale, &input.x, &input.y)) return ESP_ERR_INVALID_SIZE;
    memset(s_pixels, 0, VIEW_WIDTH * VIEW_HEIGHT * sizeof(uint16_t));
    return jd_decomp(&decoder, jpeg_write, scale) == JDR_OK ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static bool frame_ready(const uvc_host_frame_t *frame, void *context)
{
    (void)context;
    if (!frame || frame->vs_format.format != UVC_VS_FORMAT_MJPEG ||
        !frame->data || !frame->data_len || frame->data_len > JPEG_CAPACITY ||
        frame->data_len > frame->data_buffer_len) return true;
    if (xSemaphoreTake(s_frame_lock, 0) == pdTRUE) {
        memcpy(s_jpeg, frame->data, frame->data_len);
        s_jpeg_size = frame->data_len;
#ifndef LOCK_CAMERA_HOST_TEST
        s_captured_at = esp_timer_get_time();
        s_capture_generation = usb_face_stream_generation();
#endif
        uint8_t ready = 1;
        xQueueOverwrite(s_frames, &ready);
        xSemaphoreGive(s_frame_lock);
    }
    // No driver-owned frame survives this callback, including during USB unplug.
    return true;
}

static void stream_event(const uvc_host_stream_event_data_t *event, void *context)
{
    (void)context;
    if (event->type == UVC_HOST_DEVICE_DISCONNECTED) {
        atomic_store(&s_disconnected, true);
#ifndef LOCK_CAMERA_HOST_TEST
        usb_face_stream_ended();
        lock_diag_mark(DIAG_CAMERA_FRAME, false);
#endif
        ESP_LOGW(TAG, "Camera disconnected");
    } else if (event->type == UVC_HOST_TRANSFER_ERROR) {
        ESP_LOGW(TAG, "Camera USB transfer: %s", esp_err_to_name(event->transfer_error.error));
    } else if (event->type == UVC_HOST_FRAME_BUFFER_OVERFLOW) {
        ESP_LOGW(TAG, "Camera frame exceeds %u bytes; try a lower MJPEG resolution", (unsigned)JPEG_CAPACITY);
    }
}

static void host_events(void *context)
{
    (void)context;
    bool freeing = false;
    for (;;) {
        uint32_t flags = 0;
        esp_err_t err = usb_host_lib_handle_events(pdMS_TO_TICKS(100), &flags);
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT) vTaskDelay(pdMS_TO_TICKS(100));
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) (void)usb_host_device_free_all();
        if (atomic_load(&s_host_stop)) {
            if (!freeing) {
                err = usb_host_device_free_all();
                freeing = true;
                if (err == ESP_OK) flags |= USB_HOST_LIB_EVENT_FLAGS_ALL_FREE;
            }
            if ((flags & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) && usb_host_uninstall() == ESP_OK) break;
        }
    }
    xSemaphoreGive(s_host_stopped);
    vTaskDelete(NULL);
}

static void device_event(const uvc_host_driver_event_data_t *event, void *context)
{
    (void)context;
    if (event->type == UVC_HOST_DRIVER_EVENT_DEVICE_CONNECTED) {
        ESP_LOGI(TAG, "UVC device address=%u stream=%u available_formats=%u",
                 (unsigned)event->device_connected.dev_addr,
                 (unsigned)event->device_connected.uvc_stream_index,
                 (unsigned)event->device_connected.frame_info_num);
        size_t count = event->device_connected.frame_info_num;
        // Bound descriptor logging and allocation for an unknown USB device.
        if (count > 32U) count = 32U;
        if (!count) return;
        uvc_host_frame_info_t *formats = heap_caps_malloc(count * sizeof(*formats), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!formats) return;
        esp_err_t err = uvc_host_get_frame_list(event->device_connected.dev_addr,
            event->device_connected.uvc_stream_index, (uvc_host_frame_info_t (*)[])formats, &count);
        if (err == ESP_OK) {
            for (size_t i = 0; i < count; ++i) {
                ESP_LOGI(TAG, "Camera format=%d %ux%u default FPS=%.2f", formats[i].format,
                         formats[i].h_res, formats[i].v_res,
                         formats[i].default_interval ? 10000000.0 / formats[i].default_interval : 0.0);
            }
        }
        heap_caps_free(formats);
    }
}

static void preview_task(void *context)
{
    (void)context;
    uvc_host_stream_config_t config = {
        .event_cb = stream_event, .frame_cb = frame_ready,
        .usb = {.vid = UVC_HOST_ANY_VID, .pid = UVC_HOST_ANY_PID, .uvc_stream_index = 0},
        .vs_format = {.h_res = CONFIG_LOCK_CAMERA_WIDTH, .v_res = CONFIG_LOCK_CAMERA_HEIGHT,
                      .fps = CONFIG_LOCK_CAMERA_FPS, .format = UVC_VS_FORMAT_MJPEG},
        .advanced = {.frame_size = JPEG_CAPACITY, .number_of_frame_buffers = 2,
                     .number_of_urbs = 2, .urb_size = 4096, .frame_heap_caps = MALLOC_CAP_SPIRAM},
    };
    uint32_t frames = 0;
    int64_t last_report = esp_timer_get_time();
    for (;;) {
        uvc_host_stream_hdl_t stream = NULL;
        atomic_store(&s_disconnected, false);
        config.vs_format.fps = CONFIG_LOCK_CAMERA_FPS;
        esp_err_t err = uvc_host_stream_open(&config, pdMS_TO_TICKS(4000), &stream);
        if (err == ESP_ERR_NOT_FOUND) {
            // Many UVC cameras advertise only 15/30 FPS. Keep LCD rate bounded separately.
            config.vs_format.fps = 0;
            ESP_LOGW(TAG, "Camera or requested mode unavailable; retry camera default interval");
            err = uvc_host_stream_open(&config, pdMS_TO_TICKS(4000), &stream);
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "UVC open %dx%d MJPEG: %s; check VBUS, Full-Speed and camera formats",
                     CONFIG_LOCK_CAMERA_WIDTH, CONFIG_LOCK_CAMERA_HEIGHT, esp_err_to_name(err));
            // NOT_FOUND also means no camera is attached, not necessarily an unsupported mode.
            (void)status_screen("WAITING FOR CAMERA");
            if (s_display_fault) break;
            vTaskDelay(pdMS_TO_TICKS(3000));
            continue;
        }
        err = uvc_host_stream_start(stream);
        ESP_LOGI(TAG, "Camera stream start: %s", esp_err_to_name(err));
        int64_t last_frame = esp_timer_get_time();
        if (err == ESP_OK) {
            uvc_host_stream_format_t actual;
            if (uvc_host_stream_format_get(stream, &actual) == ESP_OK)
                ESP_LOGI(TAG, "Negotiated MJPEG %ux%u at %.2f FPS; LCD limit %d FPS",
                         actual.h_res, actual.v_res, (double)actual.fps, CONFIG_LOCK_CAMERA_FPS);
        }
        while (err == ESP_OK && !atomic_load(&s_disconnected) && !s_display_fault) {
            uint8_t ready;
            if (xQueueReceive(s_frames, &ready, pdMS_TO_TICKS(1000)) != pdTRUE) {
                if (esp_timer_get_time() - last_frame >= FRAME_TIMEOUT_US) {
                    ESP_LOGW(TAG, "No usable camera frames for 5 seconds; reopening stream");
                    err = ESP_ERR_TIMEOUT;
                }
                continue;
            }
            if (xSemaphoreTake(s_frame_lock, pdMS_TO_TICKS(1000)) != pdTRUE) continue;
            err = decode_frame();
#ifndef LOCK_CAMERA_HOST_TEST
            int64_t captured_at = s_captured_at;
            uint32_t generation = s_capture_generation;
#endif
            xSemaphoreGive(s_frame_lock);
            if (err == ESP_OK) {
                last_frame = esp_timer_get_time();
                err = show_pixels();
                if (err == ESP_OK) {
                    ++frames;
#ifndef LOCK_CAMERA_HOST_TEST
                    lock_diag_mark(DIAG_CAMERA_FRAME, true);
                    if (!atomic_load(&s_disconnected))
                        usb_face_publish(s_pixels, captured_at, generation);
#endif
                }
            } else {
                ESP_LOGW(TAG, "MJPEG decode failed: %s", esp_err_to_name(err));
                // Recover if all incoming JPEGs are malformed, as well as if frames stop.
                err = esp_timer_get_time() - last_frame >= FRAME_TIMEOUT_US ? ESP_ERR_TIMEOUT : ESP_OK;
            }
            int64_t now = esp_timer_get_time();
            if (now - last_report >= 10000000LL) {
                ESP_LOGI(TAG, "Preview rendered %lu frames in last report interval", (unsigned long)frames);
                frames = 0; last_report = now;
            }
            vTaskDelay(pdMS_TO_TICKS(1000 / CONFIG_LOCK_CAMERA_FPS));
        }
#ifndef LOCK_CAMERA_HOST_TEST
        usb_face_stream_ended();
#endif
        (void)uvc_host_stream_stop(stream);
        esp_err_t closed = uvc_host_stream_close(stream);
        if (closed != ESP_OK) {
            ESP_LOGE(TAG, "Camera stream close failed: %s; preview stopped", esp_err_to_name(closed));
            (void)status_screen("CAMERA CLOSE FAILED");
            break;
        }
        xQueueReset(s_frames);
        if (s_display_fault) break;
        (void)status_screen(atomic_load(&s_disconnected) ? "CAMERA DISCONNECTED" : "CAMERA RETRY");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    vTaskDelete(NULL);
}

static void release_preview_buffers(void)
{
    heap_caps_free(s_jpeg); s_jpeg = NULL;
    heap_caps_free(s_pixels); s_pixels = NULL;
    heap_caps_free(s_work); s_work = NULL;
    if (s_frames) { vQueueDelete(s_frames); s_frames = NULL; }
    if (s_frame_lock) { vSemaphoreDelete(s_frame_lock); s_frame_lock = NULL; }
    // A timed-out DMA may still own the strip and callback semaphore until reboot.
    if (!s_display_fault) {
        if (s_panel) { (void)esp_lcd_panel_del(s_panel); s_panel = NULL; }
        if (s_panel_io) { (void)esp_lcd_panel_io_del(s_panel_io); s_panel_io = NULL; }
        if (s_draw_done) { vSemaphoreDelete(s_draw_done); s_draw_done = NULL; }
        heap_caps_free(s_strip); s_strip = NULL;
    }
}

esp_err_t camera_preview_start(void)
{
    if (atomic_exchange(&s_started, true)) return ESP_ERR_INVALID_STATE;
    if (!esp_psram_is_initialized()) {
        ESP_LOGE(TAG, "PSRAM unavailable; preview disabled, verify N16R8 and Octal PSRAM settings");
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = ESP_ERR_NO_MEM;
    bool host_installed = false, driver_installed = false, host_running = false, panel_ready = false;
    s_jpeg = heap_caps_malloc(JPEG_CAPACITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_pixels = heap_caps_malloc(VIEW_WIDTH * VIEW_HEIGHT * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work = heap_caps_malloc(JPEG_WORK_SIZE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_strip = heap_caps_malloc(STRIP_ROWS * VIEW_WIDTH * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    s_frames = xQueueCreate(1, sizeof(uint8_t));
    s_frame_lock = xSemaphoreCreateMutex();
    s_host_stopped = xSemaphoreCreateBinary();
    if (!s_jpeg || !s_pixels || !s_work || !s_strip || !s_frames || !s_frame_lock || !s_host_stopped) goto failed;
    err = panel_start();
    if (err != ESP_OK) goto failed;
    panel_ready = true;
    if ((err = status_screen("WAITING FOR CAMERA")) != ESP_OK) goto failed;
    const usb_host_config_t host = {.skip_phy_setup = false, .intr_flags = ESP_INTR_FLAG_LEVEL1};
    if ((err = usb_host_install(&host)) != ESP_OK) goto failed;
    host_installed = true;
    const uvc_host_driver_config_t driver = {
        .driver_task_stack_size = 4096, .driver_task_priority = 11,
        .xCoreID = tskNO_AFFINITY, .create_background_task = true,
        .event_cb = device_event,
    };
    if ((err = uvc_host_install(&driver)) != ESP_OK) goto failed;
    driver_installed = true;
    err = ESP_ERR_NO_MEM;
    if (xTaskCreate(host_events, "camera_usb", 4096, NULL, 10, NULL) != pdPASS) goto failed;
    host_running = true;
    if (xTaskCreate(preview_task, "camera_preview", 8192, NULL, 3, NULL) != pdPASS) goto failed;
#ifndef LOCK_CAMERA_HOST_TEST
    esp_err_t face_status = usb_face_start();
    if (face_status != ESP_OK) ESP_LOGW(TAG, "USB face engine unavailable: %s", esp_err_to_name(face_status));
#endif
    ESP_LOGI(TAG, "USB preview ready. D-=19 D+=20; debug UART0 TX=43 RX=44.");
    return ESP_OK;

failed:
    if (panel_ready && !s_display_fault) (void)status_screen("PREVIEW INIT FAILED");
    bool can_stop_host = !driver_installed || uvc_host_uninstall() == ESP_OK;
    if (host_running && can_stop_host) {
        atomic_store(&s_host_stop, true);
        (void)usb_host_lib_unblock();
        if (xSemaphoreTake(s_host_stopped, pdMS_TO_TICKS(2000)) == pdTRUE) host_running = false;
    } else if (host_installed && !host_running && can_stop_host) {
        (void)usb_host_device_free_all();
        (void)usb_host_uninstall();
    }
    if (!host_running && s_host_stopped) { vSemaphoreDelete(s_host_stopped); s_host_stopped = NULL; }
    release_preview_buffers();
    return err;
}
#else
esp_err_t camera_preview_start(void) { return ESP_OK; }
#endif
