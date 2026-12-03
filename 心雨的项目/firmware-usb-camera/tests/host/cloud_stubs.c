#include <string.h>
#include "cloud.h"
#include "app_event.h"
#include "door_sensor.h"
#include "lan_identity.h"
#include "lock_ota.h"
#include "lock_store.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_https_server.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/constant_time.h"
#include "nvs.h"

int64_t esp_timer_get_time(void) { return 0; }
bool AppEvent_Send(const app_event_t *event) { return false; }
bool AppEvent_Post(app_event_type_t type) { return false; }
BaseType_t xQueueOverwrite(QueueHandle_t queue, const void *item) { return pdTRUE; }
BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t wait) { return pdFALSE; }
BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t wait) { return pdTRUE; }
QueueHandle_t xQueueCreate(unsigned length, unsigned item_size) { return (void *)1; }
void vQueueDelete(QueueHandle_t queue) {}
EventGroupHandle_t xEventGroupCreate(void) { return (void *)1; }
uint32_t xEventGroupWaitBits(EventGroupHandle_t group, uint32_t bits, BaseType_t clear, BaseType_t all, TickType_t wait) { return 0; }
uint32_t xEventGroupSetBits(EventGroupHandle_t group, uint32_t bits) { return bits; }
uint32_t xEventGroupClearBits(EventGroupHandle_t group, uint32_t bits) { return 0; }
uint32_t xEventGroupGetBits(EventGroupHandle_t group) { return 0; }
void vEventGroupDelete(EventGroupHandle_t group) {}
void vTaskDelay(TickType_t ticks) {}
void vTaskDelete(void *task) {}
BaseType_t xTaskCreate(TaskFunction_t function, const char *name, unsigned stack, void *arg, unsigned priority, void *task) { return pdFALSE; }

int httpd_req_recv(httpd_req_t *req, void *data, size_t size) { return 0; }
esp_err_t httpd_resp_set_status(httpd_req_t *req, const char *status) { return ESP_OK; }
esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type) { return ESP_OK; }
esp_err_t httpd_resp_set_hdr(httpd_req_t *req, const char *name, const char *value) { return ESP_OK; }
esp_err_t httpd_resp_sendstr(httpd_req_t *req, const char *body) { return ESP_OK; }
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *req, const char *name, char *value, size_t size) { return ESP_ERR_NOT_FOUND; }
int httpd_req_to_sockfd(httpd_req_t *req) { return 0; }
esp_err_t httpd_sess_trigger_close(httpd_handle_t handle, int socket) { return ESP_OK; }
esp_err_t httpd_ssl_start(httpd_handle_t *handle, const httpd_ssl_config_t *config) { return ESP_FAIL; }
esp_err_t httpd_ssl_stop(httpd_handle_t handle) { return ESP_OK; }
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri) { return ESP_OK; }
int getsockname(int socket, struct sockaddr *address, socklen_t *size) { return -1; }
uint32_t inet_addr(const char *address) { return 0; }
int mbedtls_ct_memcmp(const void *a, const void *b, size_t size) { return memcmp(a, b, size); }

phone_status_t phone_result(const uint8_t *client, const uint8_t *operation, uint8_t *packet, uint8_t *size) { return PHONE_INVALID; }
phone_status_t phone_submit(const uint8_t *client, const uint8_t *operation, const uint8_t *packet, uint8_t size) { return PHONE_INVALID; }
bool lan_identity_load(lan_identity_t *identity) { return false; }
uint8_t door_sensor_state(void) { return 0; }
uint8_t lock_ota_status(void) { return 0; }
bool lock_ota_supported(void) { return false; }
bool lock_ota_install(const char *origin, const char *token) { return false; }
void lock_ota_boot_check(bool healthy) {}
uint32_t lock_clock_epoch(void) { return 0; }
uint32_t lock_boot_count(void) { return 0; }
void lock_clock_synchronized(void) {}
bool lock_log_after(uint32_t sequence, lock_record_t *record) { return false; }

const esp_app_desc_t *esp_app_get_description(void)
{
    static const esp_app_desc_t description = {"test"};
    return &description;
}

esp_err_t esp_crt_bundle_attach(void *conf) { return ESP_OK; }
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config) { return NULL; }
esp_err_t esp_http_client_set_header(esp_http_client_handle_t client, const char *name, const char *value) { return ESP_OK; }
esp_err_t esp_http_client_set_url(esp_http_client_handle_t client, const char *url) { return ESP_OK; }
esp_err_t esp_http_client_set_post_field(esp_http_client_handle_t client, const char *data, int length) { return ESP_OK; }
esp_err_t esp_http_client_perform(esp_http_client_handle_t client) { return ESP_FAIL; }
int esp_http_client_get_status_code(esp_http_client_handle_t client) { return 0; }
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client) { return ESP_OK; }

esp_err_t esp_netif_init(void) { return ESP_OK; }
void *esp_netif_create_default_wifi_sta(void) { return NULL; }
void *esp_netif_create_default_wifi_ap(void) { return NULL; }
esp_err_t esp_event_loop_create_default(void) { return ESP_OK; }
esp_err_t esp_event_handler_register(esp_event_base_t base, int32_t id, void *handler, void *arg) { return ESP_OK; }
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config) { return ESP_OK; }
esp_err_t esp_wifi_init(const wifi_init_config_t *config) { return ESP_OK; }
esp_err_t esp_wifi_set_storage(int storage) { return ESP_OK; }
esp_err_t esp_wifi_set_mode(int mode) { return ESP_OK; }
esp_err_t esp_wifi_start(void) { return ESP_OK; }
esp_err_t esp_wifi_get_mac(int interface, uint8_t *mac) { return ESP_FAIL; }
esp_err_t esp_wifi_set_config(int interface, wifi_config_t *config) { return ESP_OK; }
esp_err_t esp_wifi_disconnect(void) { return ESP_OK; }
esp_err_t esp_wifi_connect(void) { return ESP_OK; }
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *ap) { return ESP_FAIL; }
void esp_fill_random(void *data, size_t size) { memset(data, 0, size); }

esp_err_t nvs_open(const char *name, int mode, nvs_handle_t *handle) { return ESP_FAIL; }
esp_err_t nvs_set_blob(nvs_handle_t handle, const char *key, const void *data, size_t size) { return ESP_FAIL; }
esp_err_t nvs_get_blob(nvs_handle_t handle, const char *key, void *data, size_t *size) { return ESP_FAIL; }
esp_err_t nvs_commit(nvs_handle_t handle) { return ESP_FAIL; }
void nvs_close(nvs_handle_t handle) {}
