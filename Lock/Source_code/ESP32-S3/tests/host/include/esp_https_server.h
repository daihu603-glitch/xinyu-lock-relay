#pragma once
#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

typedef void *httpd_handle_t;
typedef struct httpd_req {
    int method;
    size_t content_len;
    void *user_ctx;
    httpd_handle_t handle;
} httpd_req_t;
typedef esp_err_t (*httpd_uri_func_t)(httpd_req_t *req);
typedef struct {
    const char *uri;
    int method;
    httpd_uri_func_t handler;
    void *user_ctx;
} httpd_uri_t;
typedef struct {
    struct {
        int max_open_sockets;
        bool lru_purge_enable;
        int recv_wait_timeout;
        int send_wait_timeout;
    } httpd;
    const uint8_t *servercert;
    size_t servercert_len;
    const uint8_t *prvtkey_pem;
    size_t prvtkey_len;
    int port_secure;
} httpd_ssl_config_t;

#define HTTP_GET 0
#define HTTP_POST 1
#define HTTPD_SSL_CONFIG_DEFAULT() (httpd_ssl_config_t){0}

int httpd_req_recv(httpd_req_t *req, void *data, size_t size);
esp_err_t httpd_resp_set_status(httpd_req_t *req, const char *status);
esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type);
esp_err_t httpd_resp_set_hdr(httpd_req_t *req, const char *name, const char *value);
esp_err_t httpd_resp_sendstr(httpd_req_t *req, const char *body);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *req, const char *name, char *value, size_t size);
int httpd_req_to_sockfd(httpd_req_t *req);
esp_err_t httpd_sess_trigger_close(httpd_handle_t handle, int socket);
esp_err_t httpd_ssl_start(httpd_handle_t *handle, const httpd_ssl_config_t *config);
esp_err_t httpd_ssl_stop(httpd_handle_t handle);
esp_err_t httpd_register_uri_handler(httpd_handle_t handle, const httpd_uri_t *uri);
