#define CONFIG_ESP_CONSOLE_UART_DEFAULT 1
#define LOCK_CAMERA_HOST_TEST 1
#include <assert.h>
#include <setjmp.h>
#include <stdlib.h>
#include "../../main/src/camera_preview.c"

static size_t allocations, frees, alloc_calls, fail_alloc;
static unsigned create_calls, fail_create, usb_installs, usb_removes, uvc_removes, closes, opens, starts;
static unsigned draw_calls, io_deletes, panel_deletes, format_capacity;
static bool psram, dma_timeout, io_fail, panel_fail, usb_fail, uvc_fail;
static bool fallback, stall, unplug, bad_jpeg, stop_after_close;
static JRESULT decode_result;
static int64_t now;
static float fps_requested[4];
static jmp_buf loop_end;

static void *allocate(size_t n)
{
    ++alloc_calls;
    if (fail_alloc && alloc_calls == fail_alloc) return NULL;
    void *p = calloc(1, n);
    assert(p);
    ++allocations;
    return p;
}
void *heap_caps_malloc(size_t n, unsigned caps) { (void)caps; return allocate(n); }
void heap_caps_free(void *p) { if (p) { ++frees; free(p); } }
SemaphoreHandle_t xSemaphoreCreateBinary(void) { return allocate(1); }
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return allocate(1); }
void vSemaphoreDelete(SemaphoreHandle_t p) { heap_caps_free(p); }
QueueHandle_t xQueueCreate(unsigned n, unsigned size) { (void)n; (void)size; return allocate(1); }
void vQueueDelete(QueueHandle_t p) { heap_caps_free(p); }
BaseType_t xQueueOverwrite(QueueHandle_t q, const void *p) { (void)q; (void)p; return pdTRUE; }
BaseType_t xQueueReset(QueueHandle_t q) { (void)q; return pdTRUE; }
BaseType_t xQueueReceive(QueueHandle_t q, void *p, TickType_t ticks)
{
    (void)q; (void)p;
    now += (int64_t)ticks * 1000;
    if (unplug) atomic_store(&s_disconnected, true);
    return stall || unplug ? pdFALSE : pdTRUE;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t p, TickType_t ticks)
{
    (void)ticks;
    if (p == s_host_stopped && atomic_load(&s_host_stop)) host_events(NULL);
    return p == s_draw_done && dma_timeout ? pdFALSE : pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t p) { (void)p; return pdTRUE; }
BaseType_t xSemaphoreGiveFromISR(SemaphoreHandle_t p, BaseType_t *wake) { (void)p; *wake = pdFALSE; return pdTRUE; }
BaseType_t xTaskCreate(TaskFunction_t f, const char *name, unsigned stack, void *arg, unsigned priority, void *task)
{
    (void)f; (void)name; (void)stack; (void)arg; (void)priority; (void)task;
    return ++create_calls == fail_create ? pdFALSE : pdPASS;
}
void vTaskDelete(void *p) { (void)p; }
void vTaskDelay(TickType_t ticks)
{
    now += (int64_t)ticks * 1000;
    if (stop_after_close && closes) longjmp(loop_end, 1);
}
int64_t esp_timer_get_time(void) { return now; }
bool esp_psram_is_initialized(void) { return psram; }
const char *esp_err_to_name(esp_err_t err) { (void)err; return "test error"; }
esp_err_t gpio_config(const gpio_config_t *p) { (void)p; return ESP_OK; }
esp_err_t gpio_set_level(int gpio, int level) { (void)gpio; (void)level; return ESP_OK; }
esp_err_t esp_lcd_new_panel_io_spi(esp_lcd_spi_bus_handle_t bus, const esp_lcd_panel_io_spi_config_t *config, esp_lcd_panel_io_handle_t *out)
{
    (void)bus; (void)config;
    if (io_fail) return ESP_FAIL;
    *out = allocate(1); return ESP_OK;
}
esp_err_t esp_lcd_new_panel_st7789(esp_lcd_panel_io_handle_t io, const esp_lcd_panel_dev_config_t *config, esp_lcd_panel_handle_t *out)
{
    (void)io; (void)config;
    if (panel_fail) return ESP_FAIL;
    *out = allocate(1); return ESP_OK;
}
esp_err_t esp_lcd_panel_reset(esp_lcd_panel_handle_t p) { (void)p; return ESP_OK; }
esp_err_t esp_lcd_panel_init(esp_lcd_panel_handle_t p) { (void)p; return ESP_OK; }
esp_err_t esp_lcd_panel_swap_xy(esp_lcd_panel_handle_t p, bool b) { (void)p; (void)b; return ESP_OK; }
esp_err_t esp_lcd_panel_mirror(esp_lcd_panel_handle_t p, bool x, bool y) { (void)p; (void)x; (void)y; return ESP_OK; }
esp_err_t esp_lcd_panel_invert_color(esp_lcd_panel_handle_t p, bool b) { (void)p; (void)b; return ESP_OK; }
esp_err_t esp_lcd_panel_disp_on_off(esp_lcd_panel_handle_t p, bool b) { (void)p; (void)b; return ESP_OK; }
esp_err_t esp_lcd_panel_del(esp_lcd_panel_handle_t p) { ++panel_deletes; heap_caps_free(p); return ESP_OK; }
esp_err_t esp_lcd_panel_io_del(esp_lcd_panel_io_handle_t p) { ++io_deletes; heap_caps_free(p); return ESP_OK; }
esp_err_t esp_lcd_panel_draw_bitmap(esp_lcd_panel_handle_t p, int x, int y, int right, int bottom, const void *pixels)
{
    (void)p; (void)x; (void)y; (void)right; (void)bottom; (void)pixels;
    ++draw_calls; return ESP_OK;
}
JRESULT jd_prepare(JDEC *d, UINT (*read)(JDEC *, BYTE *, UINT), void *work, UINT size, void *context)
{
    (void)read; (void)work; (void)size;
    d->width = 320; d->height = 240; d->device = context;
    return bad_jpeg ? JDR_INP : decode_result;
}
JRESULT jd_decomp(JDEC *d, UINT (*write)(JDEC *, void *, JRECT *), BYTE scale)
{ (void)d; (void)write; (void)scale; return JDR_OK; }
esp_err_t usb_host_install(const usb_host_config_t *p) { (void)p; ++usb_installs; return usb_fail ? ESP_FAIL : ESP_OK; }
esp_err_t usb_host_uninstall(void) { ++usb_removes; return ESP_OK; }
esp_err_t usb_host_lib_handle_events(TickType_t ticks, uint32_t *flags)
{ (void)ticks; *flags = USB_HOST_LIB_EVENT_FLAGS_ALL_FREE; return ESP_OK; }
esp_err_t usb_host_device_free_all(void) { return ESP_OK; }
esp_err_t usb_host_lib_unblock(void) { return ESP_OK; }
esp_err_t uvc_host_install(const uvc_host_driver_config_t *p) { (void)p; return uvc_fail ? ESP_FAIL : ESP_OK; }
esp_err_t uvc_host_uninstall(void) { ++uvc_removes; return ESP_OK; }
esp_err_t uvc_host_get_frame_list(uint8_t addr, uint8_t stream, uvc_host_frame_info_t (*list)[], size_t *size)
{
    (void)addr; (void)stream;
    format_capacity = (unsigned)*size;
    (*list)[0] = (uvc_host_frame_info_t){.format = UVC_VS_FORMAT_MJPEG, .h_res=320, .v_res=240};
    *size = 1; return ESP_OK;
}
esp_err_t uvc_host_stream_open(const uvc_host_stream_config_t *p, TickType_t ticks, uvc_host_stream_hdl_t *out)
{
    (void)ticks; assert(opens < 4); fps_requested[opens++] = p->vs_format.fps;
    if (fallback && opens == 1) return ESP_ERR_NOT_FOUND;
    *out = (void *)1; return ESP_OK;
}
esp_err_t uvc_host_stream_start(uvc_host_stream_hdl_t p) { (void)p; ++starts; return ESP_OK; }
esp_err_t uvc_host_stream_stop(uvc_host_stream_hdl_t p) { (void)p; return ESP_OK; }
esp_err_t uvc_host_stream_close(uvc_host_stream_hdl_t p) { (void)p; ++closes; return ESP_OK; }
esp_err_t uvc_host_stream_format_get(uvc_host_stream_hdl_t p, uvc_host_stream_format_t *out)
{ (void)p; *out = (uvc_host_stream_format_t){.h_res=320,.v_res=240,.fps=30}; return ESP_OK; }

static void reset(void)
{
    assert(allocations == frees);
    allocations = frees = alloc_calls = fail_alloc = 0;
    create_calls = fail_create = usb_installs = usb_removes = uvc_removes = 0;
    closes = opens = starts = draw_calls = io_deletes = panel_deletes = format_capacity = 0;
    psram = true;
    dma_timeout = io_fail = panel_fail = usb_fail = uvc_fail = false;
    fallback = stall = unplug = bad_jpeg = stop_after_close = false;
    decode_result = JDR_OK; now = 0;
    atomic_store(&s_started, false); atomic_store(&s_host_stop, false); atomic_store(&s_disconnected, false);
    s_display_fault = false; s_jpeg_size = 0;
}
static void dispose(void)
{
    s_display_fault = false; // Simulated DMA has completed at this test boundary.
    release_preview_buffers();
    if (s_host_stopped) { vSemaphoreDelete(s_host_stopped); s_host_stopped = NULL; }
    assert(allocations == frees);
}

int main(void)
{
    reset(); psram = false;
    assert(camera_preview_start() == ESP_ERR_INVALID_STATE && allocations == 0);
    for (size_t i = 1; i <= 8; ++i) {
        reset(); fail_alloc = i;
        assert(camera_preview_start() == ESP_ERR_NO_MEM && allocations == frees);
    }
    reset(); io_fail = true;
    assert(camera_preview_start() == ESP_FAIL && allocations == frees);
    reset(); panel_fail = true;
    assert(camera_preview_start() == ESP_FAIL && io_deletes == 1 && allocations == frees);
    reset(); usb_fail = true;
    assert(camera_preview_start() == ESP_FAIL && allocations == frees);
    reset(); uvc_fail = true;
    assert(camera_preview_start() == ESP_FAIL && usb_removes == 1 && allocations == frees);
    for (unsigned i = 1; i <= 2; ++i) {
        reset(); fail_create = i;
        assert(camera_preview_start() == ESP_ERR_NO_MEM && uvc_removes == 1 && usb_removes == 1);
        assert(allocations == frees);
    }
    reset(); dma_timeout = true;
    assert(camera_preview_start() == ESP_ERR_TIMEOUT && usb_installs == 0 && s_display_fault);
    assert(s_strip && s_draw_done && s_panel_io && allocations > frees);
    unsigned draws = draw_calls;
    assert(show_pixels() == ESP_ERR_INVALID_STATE && draw_calls == draws);
    dispose();

    reset(); assert(camera_preview_start() == ESP_OK);
    size_t before = alloc_calls;
    assert(camera_preview_start() == ESP_ERR_INVALID_STATE && alloc_calls == before);
    uint8_t data[] = {1,2,3,4};
    uvc_host_frame_t frame = {.vs_format={.format=UVC_VS_FORMAT_MJPEG}, .data=data, .data_len=4, .data_buffer_len=4};
    assert(frame_ready(&frame, NULL) && s_jpeg_size == 4 && memcmp(s_jpeg, data, 4) == 0);
    frame.data_len = 5;
    assert(frame_ready(&frame, NULL) && s_jpeg_size == 4);
    frame.data_len = 4; frame.vs_format.format = UVC_VS_FORMAT_YUY2;
    assert(frame_ready(&frame, NULL) && s_jpeg_size == 4);
    frame.data_len = JPEG_CAPACITY + 1; frame.data_buffer_len = frame.data_len;
    assert(frame_ready(&frame, NULL) && s_jpeg_size == 4);
    assert(frame_ready(NULL, NULL));
    jpeg_input_t input = {.offset=3}; JDEC decoder = {.device=&input}; uint8_t read[8] = {0};
    assert(jpeg_read(&decoder, read, sizeof(read)) == 1 && read[0] == 4);
    input.offset = 100;
    assert(jpeg_read(&decoder, read, sizeof(read)) == 0);
    uint8_t rgb[] = {255,0,0}; JRECT rect = {.left=319,.right=319,.top=239,.bottom=239};
    input.x = input.y = 0;
    assert(jpeg_write(&decoder, rgb, &rect) == 1 && s_pixels[319+239*VIEW_WIDTH] == 0x00f8);
    input.x = 1;
    assert(jpeg_write(&decoder, rgb, &rect) == 0);
    uvc_host_driver_event_data_t attached = {.type=UVC_HOST_DRIVER_EVENT_DEVICE_CONNECTED, .device_connected={.frame_info_num=100}};
    device_event(&attached, NULL);
    assert(format_capacity == 32);
    dispose();

    for (unsigned i = 0; i < 4; ++i) {
        reset(); assert(camera_preview_start() == ESP_OK);
        fallback = i == 0; stall = i <= 1; unplug = i == 2; bad_jpeg = i == 3;
        stop_after_close = true;
        if (!setjmp(loop_end)) preview_task(NULL);
        assert(closes == 1 && starts == 1);
        if (fallback) assert(opens == 2 && fps_requested[0] == 5 && fps_requested[1] == 0);
        else assert(opens == 1);
        if (!unplug) assert(now >= FRAME_TIMEOUT_US);
        dispose();
    }
    puts("camera_preview: allocation failures, LCD/USB/task failures, DMA ownership, duplicate start, frame bounds, JPEG bounds, descriptor limit, FPS fallback, stall, unplug and bad-JPEG recovery passed");
    return 0;
}
