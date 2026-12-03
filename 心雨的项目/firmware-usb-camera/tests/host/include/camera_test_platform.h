#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_timer.h"

#define CONFIG_ESP_CONSOLE_UART_DEFAULT 1
#define CONFIG_LOCK_CAMERA_WIDTH 320
#define CONFIG_LOCK_CAMERA_HEIGHT 240
#define CONFIG_LOCK_CAMERA_FPS 5
#define CONFIG_LOCK_PREVIEW_SPI_MHZ 20
#define CONFIG_LOCK_PREVIEW_MIRROR_X 0
#define CONFIG_LOCK_PREVIEW_MIRROR_Y 0
#define CONFIG_LOCK_PREVIEW_INVERT 1
#define PREVIEW_DC 2
#define PREVIEW_CS 1
#define PREVIEW_RST 38
#define PREVIEW_BLK 47
#define LCD_HOST 1
#define GPIO_MODE_OUTPUT 1
#define LCD_RGB_ELEMENT_ORDER_BGR 1
#define ESP_INTR_FLAG_LEVEL1 1
#define tskNO_AFFINITY -1
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_SPIRAM 2
#define MALLOC_CAP_8BIT 4
#define MALLOC_CAP_DMA 8
#define USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS 1
#define USB_HOST_LIB_EVENT_FLAGS_ALL_FREE 2
#define UVC_HOST_ANY_VID 0
#define UVC_HOST_ANY_PID 0
#define taskYIELD() ((void)0)

typedef void *SemaphoreHandle_t;
typedef void *esp_lcd_panel_handle_t;
typedef void *esp_lcd_panel_io_handle_t;
typedef void *esp_lcd_spi_bus_handle_t;
typedef struct { int unused; } esp_lcd_panel_io_event_data_t;
typedef struct {
    int dc_gpio_num, cs_gpio_num, pclk_hz, lcd_cmd_bits, lcd_param_bits, spi_mode, trans_queue_depth;
    bool (*on_color_trans_done)(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *);
} esp_lcd_panel_io_spi_config_t;
typedef struct { int reset_gpio_num, rgb_ele_order, bits_per_pixel; } esp_lcd_panel_dev_config_t;
typedef struct { int mode; uint64_t pin_bit_mask; } gpio_config_t;
SemaphoreHandle_t xSemaphoreCreateBinary(void);
SemaphoreHandle_t xSemaphoreCreateMutex(void);
BaseType_t xSemaphoreTake(SemaphoreHandle_t, TickType_t);
BaseType_t xSemaphoreGive(SemaphoreHandle_t);
BaseType_t xSemaphoreGiveFromISR(SemaphoreHandle_t, BaseType_t *);
void vSemaphoreDelete(SemaphoreHandle_t);
BaseType_t xQueueReset(QueueHandle_t);
void *heap_caps_malloc(size_t, unsigned);
void heap_caps_free(void *);
bool esp_psram_is_initialized(void);
esp_err_t gpio_config(const gpio_config_t *);
esp_err_t gpio_set_level(int, int);
esp_err_t esp_lcd_new_panel_io_spi(esp_lcd_spi_bus_handle_t, const esp_lcd_panel_io_spi_config_t *, esp_lcd_panel_io_handle_t *);
esp_err_t esp_lcd_new_panel_st7789(esp_lcd_panel_io_handle_t, const esp_lcd_panel_dev_config_t *, esp_lcd_panel_handle_t *);
esp_err_t esp_lcd_panel_reset(esp_lcd_panel_handle_t);
esp_err_t esp_lcd_panel_init(esp_lcd_panel_handle_t);
esp_err_t esp_lcd_panel_swap_xy(esp_lcd_panel_handle_t, bool);
esp_err_t esp_lcd_panel_mirror(esp_lcd_panel_handle_t, bool, bool);
esp_err_t esp_lcd_panel_invert_color(esp_lcd_panel_handle_t, bool);
esp_err_t esp_lcd_panel_disp_on_off(esp_lcd_panel_handle_t, bool);
esp_err_t esp_lcd_panel_del(esp_lcd_panel_handle_t);
esp_err_t esp_lcd_panel_io_del(esp_lcd_panel_io_handle_t);
esp_err_t esp_lcd_panel_draw_bitmap(esp_lcd_panel_handle_t, int, int, int, int, const void *);

typedef unsigned UINT;
typedef uint8_t BYTE;
typedef struct { uint16_t left, right, top, bottom; } JRECT;
typedef struct { void *device; unsigned width, height; } JDEC;
typedef enum { JDR_OK, JDR_INTR, JDR_INP } JRESULT;
JRESULT jd_prepare(JDEC *, UINT (*)(JDEC *, BYTE *, UINT), void *, UINT, void *);
JRESULT jd_decomp(JDEC *, UINT (*)(JDEC *, void *, JRECT *), BYTE);

typedef void *uvc_host_stream_hdl_t;
enum { UVC_VS_FORMAT_MJPEG = 1, UVC_VS_FORMAT_YUY2 };
enum { UVC_HOST_DEVICE_DISCONNECTED, UVC_HOST_TRANSFER_ERROR, UVC_HOST_FRAME_BUFFER_OVERFLOW };
enum { UVC_HOST_DRIVER_EVENT_DEVICE_CONNECTED };
typedef struct { unsigned h_res, v_res; float fps; int format; } uvc_host_stream_format_t;
typedef struct { uvc_host_stream_format_t vs_format; size_t data_buffer_len, data_len; uint8_t *data; } uvc_host_frame_t;
typedef struct { int type; struct { esp_err_t error; } transfer_error; } uvc_host_stream_event_data_t;
typedef struct { int type; struct { uint8_t dev_addr, uvc_stream_index; size_t frame_info_num; } device_connected; } uvc_host_driver_event_data_t;
typedef struct { int format; unsigned h_res, v_res; uint32_t default_interval; } uvc_host_frame_info_t;
typedef struct { bool skip_phy_setup; int intr_flags; } usb_host_config_t;
typedef struct {
    size_t driver_task_stack_size; unsigned driver_task_priority; int xCoreID; bool create_background_task;
    void (*event_cb)(const uvc_host_driver_event_data_t *, void *);
} uvc_host_driver_config_t;
typedef struct {
    void (*event_cb)(const uvc_host_stream_event_data_t *, void *);
    bool (*frame_cb)(const uvc_host_frame_t *, void *);
    struct { int vid, pid, uvc_stream_index; } usb;
    uvc_host_stream_format_t vs_format;
    struct { size_t frame_size; int number_of_frame_buffers, number_of_urbs, urb_size; unsigned frame_heap_caps; } advanced;
} uvc_host_stream_config_t;
esp_err_t usb_host_install(const usb_host_config_t *);
esp_err_t usb_host_uninstall(void);
esp_err_t usb_host_lib_handle_events(TickType_t, uint32_t *);
esp_err_t usb_host_lib_unblock(void);
esp_err_t usb_host_device_free_all(void);
esp_err_t uvc_host_install(const uvc_host_driver_config_t *);
esp_err_t uvc_host_uninstall(void);
esp_err_t uvc_host_get_frame_list(uint8_t, uint8_t, uvc_host_frame_info_t (*)[], size_t *);
esp_err_t uvc_host_stream_open(const uvc_host_stream_config_t *, TickType_t, uvc_host_stream_hdl_t *);
esp_err_t uvc_host_stream_start(uvc_host_stream_hdl_t);
esp_err_t uvc_host_stream_stop(uvc_host_stream_hdl_t);
esp_err_t uvc_host_stream_close(uvc_host_stream_hdl_t);
esp_err_t uvc_host_stream_format_get(uvc_host_stream_hdl_t, uvc_host_stream_format_t *);
