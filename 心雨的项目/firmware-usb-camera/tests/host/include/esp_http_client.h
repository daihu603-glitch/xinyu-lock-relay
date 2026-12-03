#pragma once
#include <stdbool.h>
#include "esp_err.h"

typedef void *esp_http_client_handle_t;
typedef struct {
    int event_id;
    void *user_data;
    void *data;
    int data_len;
} esp_http_client_event_t;
typedef esp_err_t (*esp_http_client_event_handler_t)(esp_http_client_event_t *event);
typedef struct {
    const char *url;
    int method;
    esp_err_t (*crt_bundle_attach)(void *conf);
    esp_http_client_event_handler_t event_handler;
    void *user_data;
    int timeout_ms;
    bool disable_auto_redirect;
    bool keep_alive_enable;
} esp_http_client_config_t;

#define HTTP_EVENT_ON_DATA 1
#define HTTP_METHOD_POST 1

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config);
esp_err_t esp_http_client_set_header(esp_http_client_handle_t client, const char *name, const char *value);
esp_err_t esp_http_client_set_url(esp_http_client_handle_t client, const char *url);
esp_err_t esp_http_client_set_post_field(esp_http_client_handle_t client, const char *data, int length);
esp_err_t esp_http_client_perform(esp_http_client_handle_t client);
int esp_http_client_get_status_code(esp_http_client_handle_t client);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client);
