#include "cloud.h"
#include "app_event.h"
#include "sdkconfig.h"
#include "door_sensor.h"
#include "lan_identity.h"
#include "lock_ble.h"
#include "lock_ota.h"
#include "lock_store.h"
#include "esp_app_desc.h"
#include "mbedtls/sha256.h"
#include "mbedtls/x509_crt.h"
#include "nvs.h"
#include <stdatomic.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "lwip/sockets.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "mbedtls/constant_time.h"

#define TAG "LOCK_NET"
#define WIFI_READY BIT0
#define REQUEST_TTL_MS 5000
#define REPLY_WAIT_MS 9000
#define TOKEN_LENGTH 64
#define SETUP_ADDRESS "192.168.4.1"
#define SETUP_WINDOW_US 300000000LL

enum { WIFI_SETUP_IDLE, WIFI_SETUP_CONNECTING, WIFI_SETUP_CONNECTED, WIFI_SETUP_FAILED };

typedef struct {
    uint32_t sequence;
    phone_status_t status;
    uint8_t seconds;
} net_result_t;

static EventGroupHandle_t s_wifi;
static QueueHandle_t s_results[NET_SOURCE_COUNT];
static uint32_t s_sequence[NET_SOURCE_COUNT];
static QueueHandle_t s_profiles;
static atomic_uchar s_setup;
static atomic_bool s_setup_open, s_open_requested;
static portMUX_TYPE s_lan_lock = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_ip[4];
static lan_identity_t s_identity;
static char s_authorization[72], s_setup_authorization[72];
static char s_setup_fingerprint[65];
static httpd_handle_t s_lan;

static void encode_hex(const uint8_t *bytes, size_t size, char *out)
{
    static const char alphabet[] = "0123456789abcdef";
    for (size_t i = 0; i < size; ++i) {
        out[2*i] = alphabet[bytes[i] >> 4];
        out[2*i+1] = alphabet[bytes[i] & 15];
    }
    out[2*size] = '\0';
}

static bool valid_profile(const lock_wifi_profile_t *profile);

void net_unlock_reply(const net_unlock_t *request, phone_status_t status, uint8_t seconds)
{
    net_result_t result = {request->sequence, status, seconds};
    xQueueOverwrite(s_results[request->source], &result);
}

static net_result_t submit_pin(net_source_t source, const char *pin, int64_t expires_at, bool maintenance)
{
    net_result_t result = {.status = PHONE_INVALID};
    size_t len = strlen(pin);
    if (len < 6 || len > 15 || strspn(pin, "0123456789") != len) return result;

    if (esp_timer_get_time() >= expires_at) {
        result.status = PHONE_CANCELLED;
        return result;
    }
    uint32_t seq = ++s_sequence[source];
    app_event_t event = {
        .type = EVT_NET_UNLOCK,
        .net = {.sequence = seq, .source = source, .expires_at = expires_at, .maintenance = maintenance},
    };
    memcpy(event.net.pin, pin, len + 1);
    if (!AppEvent_Send(&event)) {
        result.status = PHONE_BUSY;
        return result;
    }

    int64_t wait_until = esp_timer_get_time() + REPLY_WAIT_MS * 1000LL;
    for (;;) {
        int64_t left = wait_until - esp_timer_get_time();
        if (left < 1000 || xQueueReceive(s_results[source], &result,
                pdMS_TO_TICKS(left / 1000)) != pdTRUE) break;
        if (result.sequence == seq) return result;
    }
    // A stalled actuator or lost reply can leave the outcome uncertain.
    return (net_result_t){.status = PHONE_TIMEOUT};
}

static bool valid_token(const char *token)
{
    return strlen(token) == TOKEN_LENGTH &&
           strspn(token, "0123456789abcdef") == TOKEN_LENGTH;
}

#ifdef LOCK_LAN_TLS
extern const uint8_t lan_cert_start[] asm("_binary_lan_cert_pem_start");
extern const uint8_t lan_cert_end[] asm("_binary_lan_cert_pem_end");
extern const uint8_t lan_key_start[] asm("_binary_lan_key_pem_start");
extern const uint8_t lan_key_end[] asm("_binary_lan_key_pem_end");
#endif

static bool read_body(httpd_req_t *req, char *body, size_t capacity)
{
    if (!req->content_len || req->content_len >= capacity) return false;
    size_t offset = 0;
    while (offset < req->content_len) {
        int got = httpd_req_recv(req, body + offset, req->content_len - offset);
        if (got <= 0) return false;
        offset += got;
    }
    body[offset] = '\0';
    return !memchr(body, 0, offset);
}

static bool decode_hex(const char *text, size_t length, uint8_t *out)
{
    if (length % 2) return false;
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < length; i += 2) {
        const char *high = strchr(digits, text[i]);
        const char *low = strchr(digits, text[i + 1]);
        if (!text[i] || !text[i + 1] || !high || !low) return false;
        out[i / 2] = (high - digits) * 16 + (low - digits);
    }
    return true;
}

static esp_err_t response(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    // Close the TLS session so sequential phone polls and the relay can reuse RAM.
    httpd_resp_set_hdr(req, "Connection", "close");
    esp_err_t result = httpd_resp_sendstr(req, body);
    httpd_sess_trigger_close(req->handle, httpd_req_to_sockfd(req));
    return result;
}

static bool authorized(httpd_req_t *req, const char *expected)
{
    char authorization[sizeof("Bearer ") + TOKEN_LENGTH];
    return httpd_req_get_hdr_value_str(req, "Authorization", authorization, sizeof(authorization)) == ESP_OK &&
           strlen(authorization) == sizeof(authorization) - 1 &&
           mbedtls_ct_memcmp(authorization, expected, sizeof(authorization) - 1) == 0;
}

static bool on_setup_ap(httpd_req_t *req)
{
    struct sockaddr_storage addr;
    socklen_t size = sizeof(addr);
    if (getsockname(httpd_req_to_sockfd(req), (struct sockaddr *)&addr, &size) != 0) return false;
    if (addr.ss_family == AF_INET) {
        const struct sockaddr_in *v4 = (const struct sockaddr_in *)&addr;
        return v4->sin_addr.s_addr == inet_addr(SETUP_ADDRESS);
    }
#if CONFIG_LWIP_IPV6
    if (addr.ss_family == AF_INET6) {
        const struct sockaddr_in6 *v6 = (const struct sockaddr_in6 *)&addr;
        uint32_t mapped;
        memcpy(&mapped, &v6->sin6_addr.s6_addr[12], sizeof(mapped));
        return IN6_IS_ADDR_V4MAPPED(&v6->sin6_addr) && mapped == inet_addr(SETUP_ADDRESS);
    }
#endif
    return false;
}

static esp_err_t lan_control(httpd_req_t *req)
{
    if (!authorized(req, s_authorization)) return response(req, "401 Unauthorized", "Unauthorized");
    if (on_setup_ap(req)) return response(req, "403 Forbidden", "Connect to the lock's local network");

    const size_t id_size = PHONE_CLIENT_BYTES + PHONE_OPERATION_BYTES;
    char body[2 * (PHONE_CLIENT_BYTES + PHONE_OPERATION_BYTES + PHONE_PACKET_MAX) + 1];
    uint8_t binary[PHONE_CLIENT_BYTES + PHONE_OPERATION_BYTES + PHONE_PACKET_MAX];
    if (!read_body(req, body, sizeof(body)) || req->content_len < 2 * id_size ||
        !decode_hex(body, req->content_len, binary)) {
        return response(req, "400 Bad Request", "Invalid request");
    }

    if (req->user_ctx) {
        if (req->content_len != 2 * id_size) return response(req, "400 Bad Request", "Invalid request");
        uint8_t packet[PHONE_PACKET_MAX], size = 0;
        phone_status_t status = phone_result(binary, binary + PHONE_CLIENT_BYTES, packet, &size);
        if (status == PHONE_PENDING) return response(req, "202 Accepted", "");
        if (status != PHONE_OK) return response(req, "404 Not Found", "Unknown result");
        char hex[2 * PHONE_PACKET_MAX + 1];
        encode_hex(packet, size, hex);
        return response(req, "200 OK", hex);
    }

    phone_status_t status = phone_submit(binary, binary + PHONE_CLIENT_BYTES, binary + id_size,
                                         req->content_len / 2 - id_size);
    if (status == PHONE_OK) return response(req, "202 Accepted", "");
    if (status == PHONE_BUSY) return response(req, "409 Conflict", "Busy");
    return response(req, "400 Bad Request", "Invalid request");
}

static bool notifiable(const lock_record_t *record)
{
    return record->method == LOG_TAMPER ||
           (record->method <= LOG_REMOTE && record->result == 1) ||
           (record->method == LOG_LAN && record->result == 1) ||
           (record->method == LOG_DOOR && (record->result == 2 || record->result == DOOR_OPEN_TOO_LONG));
}

static bool notification_after(uint32_t sequence, bool latest, lock_record_t *result)
{
    for (unsigned i = 0; i < LOCK_LOG_CAPACITY; ++i) {
        lock_record_t record;
        unsigned index = latest ? i : LOCK_LOG_CAPACITY - 1 - i;
        if (!lock_log_read(index, &record)) {
            if (latest) break;
            continue;
        }
        if (notifiable(&record) && (latest || record.sequence > sequence)) {
            *result = record;
            return true;
        }
    }
    return false;
}

static esp_err_t lan_notifications(httpd_req_t *req)
{
    if (!authorized(req, s_authorization)) return response(req, "401 Unauthorized", "Unauthorized");
    if (on_setup_ap(req)) return response(req, "403 Forbidden", "Connect to the lock's local network");

    uint32_t sequence = 0;
    if (req->method == HTTP_POST) {
        char body[11];
        if (!read_body(req, body, sizeof(body))) return response(req, "400 Bad Request", "Invalid cursor");
        for (size_t i = 0; body[i]; ++i) {
            unsigned digit = (unsigned)(body[i] - '0');
            if (digit > 9 || sequence > (UINT32_MAX - digit) / 10) {
                return response(req, "400 Bad Request", "Invalid cursor");
            }
            sequence = sequence * 10 + digit;
        }
    }

    lock_record_t record;
    if (!notification_after(sequence, req->method == HTTP_GET, &record)) {
        return response(req, req->method == HTTP_GET ? "200 OK" : "204 No Content",
                        req->method == HTTP_GET ? "0" : "");
    }
    char reply[96];
    if (req->method == HTTP_GET) {
        snprintf(reply, sizeof(reply), "%lu", (unsigned long)record.sequence);
    } else {
        snprintf(reply, sizeof(reply), "%lu %lu %lu %lu %u %u",
                 (unsigned long)record.sequence, (unsigned long)record.boot,
                 (unsigned long)record.seconds, (unsigned long)record.epoch,
                 record.method, record.result);
    }
    return response(req, "200 OK", reply);
}

static esp_err_t lan_setup(httpd_req_t *req)
{
    if (!on_setup_ap(req) || !atomic_load(&s_setup_open)) {
        return response(req, "403 Forbidden", "Join the lock's setup network");
    }
    unsigned state = atomic_load(&s_setup);
    char setup_authorization[sizeof(s_setup_authorization)];
    uint8_t ip[4];
    portENTER_CRITICAL(&s_lan_lock);
    memcpy(setup_authorization, s_setup_authorization, sizeof(setup_authorization));
    memcpy(ip, s_ip, sizeof(ip));
    portEXIT_CRITICAL(&s_lan_lock);
    if (!authorized(req, setup_authorization)) return response(req, "401 Unauthorized", "Unauthorized");

    if (req->method == HTTP_GET) {
        char reply[96];
        snprintf(reply, sizeof(reply), "%u %u.%u.%u.%u %s", state, ip[0], ip[1], ip[2], ip[3],
                 state == WIFI_SETUP_CONNECTED ? s_authorization + 7 : "-");
        return response(req, "200 OK", reply);
    }

    char body[2 * (2 + 32 + 64) + 1];
    uint8_t bytes[2 + 32 + 64];
    if (!read_body(req, body, sizeof(body)) || req->content_len < 6 ||
        !decode_hex(body, req->content_len, bytes)) {
        return response(req, "400 Bad Request", "Invalid Wi-Fi profile");
    }
    unsigned ssid = bytes[0], pass = bytes[1];
    if (!ssid || ssid > 32 || pass < 8 || pass > 64 || req->content_len != 2 * (2 + ssid + pass) ||
        memchr(bytes + 2, 0, ssid + pass)) {
        return response(req, "400 Bad Request", "Invalid Wi-Fi profile");
    }
    lock_wifi_profile_t profile = {0};
    memcpy(profile.ssid, bytes + 2, ssid);
    memcpy(profile.password, bytes + 2 + ssid, pass);
    if (!valid_profile(&profile)) return response(req, "400 Bad Request", "Invalid Wi-Fi profile");

    if (state == WIFI_SETUP_CONNECTING || state == WIFI_SETUP_CONNECTED) {
        return response(req, "409 Conflict", "Setup already submitted");
    }
    atomic_store(&s_setup, WIFI_SETUP_CONNECTING);
    esp_err_t result = response(req, "202 Accepted", "");
    // The AP channel can change when the STA joins. Let the HTTPS acknowledgment leave first.
    if (xQueueSend(s_profiles, &profile, 0) != pdTRUE) atomic_store(&s_setup, WIFI_SETUP_FAILED);
    return result;
}

static esp_err_t lan_unlock(httpd_req_t *req)
{
    if (!authorized(req, s_authorization)) return response(req, "401 Unauthorized", "Unauthorized");
    if (on_setup_ap(req)) return response(req, "403 Forbidden", "Connect to the lock's local network");

    int64_t expires_at = esp_timer_get_time() + REQUEST_TTL_MS * 1000LL;
    char pin[16] = {0};
    if (req->content_len < 6 || req->content_len >= sizeof(pin)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "Invalid PIN format");
    }
    size_t offset = 0;
    while (offset < req->content_len) {
        int got = httpd_req_recv(req, pin + offset, req->content_len - offset);
        if (got <= 0) return ESP_FAIL;
        offset += got;
    }
    if (strlen(pin) != offset) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "Invalid PIN format");
    }

    net_result_t result = submit_pin(NET_LAN, pin, expires_at, false);
    char reply[16];
    snprintf(reply, sizeof(reply), "%u %u", result.status, result.seconds);
    return response(req, "200 OK", reply);
}

static void lan_start(void)
{
    if (s_lan) return;
    httpd_ssl_config_t config = HTTPD_SSL_CONFIG_DEFAULT();
    if (!lan_identity_load(&s_identity)) {
        ESP_LOGE(TAG, "Unable to load or generate LAN identity");
        return;
    }
    config.servercert = s_identity.cert;
    config.servercert_len = s_identity.cert_len;
    config.prvtkey_pem = s_identity.key;
    config.prvtkey_len = s_identity.key_len;
#ifdef LOCK_LAN_TLS
    if (valid_token(CONFIG_LOCK_LAN_TOKEN)) {
        mbedtls_x509_crt cert;
        mbedtls_x509_crt_init(&cert);
        int rc = mbedtls_x509_crt_parse(&cert, lan_cert_start, lan_cert_end - lan_cert_start);
        if (!rc) rc = mbedtls_sha256(cert.raw.p, cert.raw.len, s_identity.fingerprint, 0);
        mbedtls_x509_crt_free(&cert);
        if (rc) return;
        for (unsigned i = 0; i < 32; ++i) {
            char pair[3] = {CONFIG_LOCK_LAN_TOKEN[2*i], CONFIG_LOCK_LAN_TOKEN[2*i+1], 0};
            s_identity.token[i] = (uint8_t)strtoul(pair, NULL, 16);
        }
        config.servercert = lan_cert_start;
        config.servercert_len = lan_cert_end - lan_cert_start;
        config.prvtkey_pem = lan_key_start;
        config.prvtkey_len = lan_key_end - lan_key_start;
    }
#endif
    memcpy(s_authorization, "Bearer ", 7);
    encode_hex(s_identity.token, sizeof(s_identity.token), s_authorization + 7);
#if CONFIG_BT_NIMBLE_ENABLED
    lock_ble_start(s_identity.token);
#endif
    config.httpd.max_open_sockets = 2;
    config.httpd.lru_purge_enable = true;
    config.httpd.recv_wait_timeout = 5;
    config.httpd.send_wait_timeout = 5;
    config.port_secure = 8443;
    static const bool result_endpoint = true;
    const httpd_uri_t routes[] = {
        {.uri = "/v1/unlock", .method = HTTP_POST, .handler = lan_unlock},
        {.uri = "/v1/control", .method = HTTP_POST, .handler = lan_control},
        {.uri = "/v1/result", .method = HTTP_POST, .handler = lan_control, .user_ctx = (void *)&result_endpoint},
        {.uri = "/v1/notifications", .method = HTTP_GET, .handler = lan_notifications},
        {.uri = "/v1/notifications", .method = HTTP_POST, .handler = lan_notifications},
        {.uri = "/v1/setup", .method = HTTP_POST, .handler = lan_setup},
        {.uri = "/v1/setup", .method = HTTP_GET, .handler = lan_setup},
    };
    esp_err_t error = httpd_ssl_start(&s_lan, &config);
    for (size_t i = 0; error == ESP_OK && i < sizeof(routes) / sizeof(routes[0]); ++i) {
        error = httpd_register_uri_handler(s_lan, &routes[i]);
    }
    if (error == ESP_OK) {
        ESP_LOGI(TAG, "LAN HTTPS ready on port 8443");
    } else {
        if (s_lan) httpd_ssl_stop(s_lan);
        s_lan = NULL;
        ESP_LOGE(TAG, "LAN HTTPS: %s", esp_err_to_name(error));
    }
}

typedef struct {
    char text[96];
    size_t length;
    bool overflow;
} relay_response_t;

static esp_err_t relay_event(esp_http_client_event_t *event)
{
    relay_response_t *response = event->user_data;
    if (event->event_id == HTTP_EVENT_ON_DATA) {
        if (event->data_len < 0 || (size_t)event->data_len >= sizeof(response->text) - response->length) {
            response->overflow = true;
        } else if (!response->overflow) {
            memcpy(response->text + response->length, event->data, event->data_len);
            response->length += event->data_len;
            response->text[response->length] = '\0';
        }
    }
    return ESP_OK;
}

static int relay_post(esp_http_client_handle_t client, relay_response_t *response,
                      const char *endpoint, const char *body)
{
    char url[288];
    int length = snprintf(url, sizeof(url), "%s%s", CONFIG_LOCK_RELAY_URL, endpoint);
    if (length < 0 || length >= sizeof(url)) return 0;
    memset(response, 0, sizeof(*response));
    if (esp_http_client_set_url(client, url) != ESP_OK ||
        esp_http_client_set_post_field(client, body, strlen(body)) != ESP_OK) return 0;
    if (esp_http_client_perform(client) != ESP_OK || response->overflow) return 0;
    return esp_http_client_get_status_code(client);
}

static void relay_heartbeat(esp_http_client_handle_t client, relay_response_t *response)
{
    char report[96];
    snprintf(report, sizeof(report), "%s %lu %u %lu %u %u", esp_app_get_description()->version,
             (unsigned long)lock_boot_count(), door_sensor_state(), (unsigned long)lock_clock_epoch(),
             lock_ota_status(), lock_ota_supported());
    relay_post(client, response, "/v1/device/heartbeat", report);
}

static void relay_task(void *arg)
{
    (void)arg;
    relay_response_t response;
    esp_http_client_config_t config = {
        .url = CONFIG_LOCK_RELAY_URL,
        .method = HTTP_METHOD_POST,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = relay_event,
        .user_data = &response,
        .timeout_ms = 3500,
        .disable_auto_redirect = true,
        .keep_alive_enable = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        ESP_LOGE(TAG, "Relay client initialization failed");
        vTaskDelete(NULL);
        return;
    }
    if (esp_http_client_set_header(client, "Authorization", "Bearer " CONFIG_LOCK_RELAY_TOKEN) != ESP_OK ||
        esp_http_client_set_header(client, "Content-Type", "text/plain") != ESP_OK) {
        esp_http_client_cleanup(client);
        ESP_LOGE(TAG, "Relay client header setup failed");
        vTaskDelete(NULL);
        return;
    }
    uint32_t uploaded = 0;
    int64_t heartbeat_at = 0;
    for (;;) {
        xEventGroupWaitBits(s_wifi, WIFI_READY, pdFALSE, pdTRUE, portMAX_DELAY);
        if (lock_clock_epoch()) {
            int64_t started = esp_timer_get_time();
            if (started >= heartbeat_at) {
                relay_heartbeat(client, &response);
                heartbeat_at = started + 4000000LL;
            }
            started = esp_timer_get_time();
            int http_status = relay_post(client, &response, "/v1/device/claim", "");
            char id[33], pin[16], extra;
            unsigned ttl;
            bool maintenance = false;
            int parsed = 0;
            if (http_status == 200) {
                parsed = sscanf(response.text, "%32[0-9a-f] %4u %15[0-9] %c", id, &ttl, pin, &extra);
                if (parsed != 3) {
                    parsed = sscanf(response.text, "%32[0-9a-f] %4u ota %15[0-9] %c", id, &ttl, pin, &extra);
                    maintenance = parsed == 3;
                }
            }
            if (parsed == 3 && strlen(id) == 32 && ttl > 0 && ttl <= REQUEST_TTL_MS) {
                net_result_t result = submit_pin(NET_REMOTE, pin, started + ttl * 1000LL, maintenance);
                char reply[48];
                snprintf(reply, sizeof(reply), "%s %u %u", id, result.status, result.seconds);
                for (int attempt = 0; attempt < 2; ++attempt) {
                    if (relay_post(client, &response, "/v1/device/result", reply) != 0) break;
                    vTaskDelay(pdMS_TO_TICKS(300));
                }
                if (maintenance && result.status == PHONE_OK) {
                    relay_post(client, &response, "/v1/device/updating", "");
                    bool reboot = lock_ota_install(CONFIG_LOCK_RELAY_URL, CONFIG_LOCK_RELAY_TOKEN);
                    relay_heartbeat(client, &response);
                    if (reboot) {
                        while (!AppEvent_Post(EVT_OTA_REBOOT)) vTaskDelay(pdMS_TO_TICKS(100));
                    }
                }
            }
            for (unsigned i = 0; i < 3; ++i) {
                lock_record_t record;
                if (!lock_log_after(uploaded, &record)) break;
                char message[104], identity[17];
                encode_hex(s_identity.fingerprint, 8, identity);
                snprintf(message, sizeof(message), "%s %lu %lu %lu %lu %u %u", identity,
                         (unsigned long)record.sequence, (unsigned long)record.boot,
                         (unsigned long)record.seconds, (unsigned long)record.epoch, record.method, record.result);
                if (relay_post(client, &response, "/v1/device/event", message) != 204) break;
                uploaded = record.sequence;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        ESP_LOGI(TAG, "Wi-Fi IPv4: " IPSTR, IP2STR(&event->ip_info.ip));
        const uint8_t *address = (const uint8_t *)&event->ip_info.ip.addr;
        portENTER_CRITICAL(&s_lan_lock);
        memcpy(s_ip, address, sizeof(s_ip));
        portEXIT_CRITICAL(&s_lan_lock);
        xEventGroupSetBits(s_wifi, WIFI_READY);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "Wi-Fi disconnected, reason=%u",
                 data ? (unsigned)((const wifi_event_sta_disconnected_t *)data)->reason : 0U);
        xEventGroupClearBits(s_wifi, WIFI_READY);
        portENTER_CRITICAL(&s_lan_lock);
        memset(s_ip, 0, sizeof(s_ip));
        portEXIT_CRITICAL(&s_lan_lock);
    }
}

static esp_err_t wifi_start(void)
{
    esp_err_t error = esp_netif_init();
    if (error != ESP_OK) return error;
    error = esp_event_loop_create_default();
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) return error;
    if (!esp_netif_create_default_wifi_sta() || !esp_netif_create_default_wifi_ap()) return ESP_FAIL;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if ((error = esp_wifi_init(&init)) != ESP_OK ||
        (error = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, wifi_event, NULL)) != ESP_OK ||
        (error = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL)) != ESP_OK ||
        (error = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
        (error = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK) return error;

    ESP_LOGI(TAG, "Starting Wi-Fi radio");
    return esp_wifi_start();
}

static bool start_setup_ap(void)
{
    static const char ssid[] = CONFIG_LOCK_SETUP_AP_SSID;
    static const char password[] = CONFIG_LOCK_SETUP_AP_PASSWORD;
    wifi_config_t config = {.ap = {.authmode = WIFI_AUTH_WPA2_PSK, .max_connection = 2, .channel = 1}};
    _Static_assert(sizeof(ssid) > 1 && sizeof(ssid) - 1 <= sizeof(config.ap.ssid),
                   "Setup hotspot name must contain 1 to 32 bytes");
    _Static_assert(sizeof(password) >= 9 && sizeof(password) <= sizeof(config.ap.password),
                   "Setup hotspot password must contain 8 to 63 bytes");
    config.ap.ssid_len = sizeof(ssid) - 1;
    memcpy(config.ap.ssid, ssid, config.ap.ssid_len);
    memcpy(config.ap.password, password, sizeof(password));

    uint8_t setup_random[32];
    esp_fill_random(setup_random, sizeof(setup_random));
    char setup_code[65];
    encode_hex(setup_random, sizeof(setup_random), setup_code);
    atomic_store(&s_setup_open, false);
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK ||
        esp_wifi_set_config(WIFI_IF_AP, &config) != ESP_OK) {
        esp_wifi_set_mode(WIFI_MODE_STA);
        return false;
    }
    portENTER_CRITICAL(&s_lan_lock);
    memcpy(s_setup_authorization, "Bearer ", 7);
    memcpy(s_setup_authorization + 7, setup_code, sizeof(setup_code));
    encode_hex(s_identity.fingerprint, sizeof(s_identity.fingerprint), s_setup_fingerprint);
    portEXIT_CRITICAL(&s_lan_lock);
    atomic_store(&s_setup, WIFI_SETUP_IDLE);
    atomic_store(&s_setup_open, true);
    ESP_LOGI(TAG, "Setup AP ready on " SETUP_ADDRESS ":8443 (5 minutes)");
    printf("Setup SSID: %s\nSetup password: %s\nSetup code: %s.%s\n",
           ssid, password, s_setup_fingerprint, setup_code);
    fflush(stdout);
    return true;
}

void lock_wifi_open_setup(void)
{
    atomic_store(&s_open_requested, true);
}

bool lock_wifi_setup_code(char code[LOCK_SETUP_CODE_SIZE])
{
    portENTER_CRITICAL(&s_lan_lock);
    bool open = atomic_load(&s_setup_open) && atomic_load(&s_setup) != WIFI_SETUP_CONNECTED;
    if (open) {
        memcpy(code, s_setup_fingerprint, TOKEN_LENGTH);
        code[TOKEN_LENGTH] = '.';
        memcpy(code + TOKEN_LENGTH + 1, s_setup_authorization + 7, TOKEN_LENGTH + 1);
    }
    portEXIT_CRITICAL(&s_lan_lock);
    return open;
}

static bool valid_profile(const lock_wifi_profile_t *profile)
{
    size_t ssid = strnlen(profile->ssid, sizeof(profile->ssid));
    size_t pass = strnlen(profile->password, sizeof(profile->password));
    return ssid && ssid <= 32 && pass >= 8 && pass <= 64 &&
           (pass != 64 || strspn(profile->password, "0123456789abcdefABCDEF") == 64);
}

static bool start_profile(const lock_wifi_profile_t *profile)
{
    esp_wifi_disconnect();
    xEventGroupClearBits(s_wifi, WIFI_READY);
    portENTER_CRITICAL(&s_lan_lock);
    memset(s_ip, 0, sizeof(s_ip));
    portEXIT_CRITICAL(&s_lan_lock);
    if (!valid_profile(profile)) return false;
    wifi_config_t wifi = {.sta = {.threshold.authmode = WIFI_AUTH_WPA2_PSK}};
    memcpy(wifi.sta.ssid, profile->ssid, strlen(profile->ssid));
    memcpy(wifi.sta.password, profile->password, strlen(profile->password));
    return esp_wifi_set_config(WIFI_IF_STA, &wifi) == ESP_OK && esp_wifi_connect() == ESP_OK;
}

static bool store_profile(lock_wifi_profile_t *profile, bool write)
{
    nvs_handle_t nvs;
    if (nvs_open("lock_net", NVS_READWRITE, &nvs) != ESP_OK) return false;
    size_t length = sizeof(*profile);
    bool ok = write ? nvs_set_blob(nvs, "wifi_v1", profile, length) == ESP_OK && nvs_commit(nvs) == ESP_OK :
        nvs_get_blob(nvs, "wifi_v1", profile, &length) == ESP_OK && length == sizeof(*profile) && valid_profile(profile);
    nvs_close(nvs);
    return ok;
}

static void sntp_synchronized(struct timeval *now)
{
    (void)now;
    lock_clock_synchronized();
}

static void network_task(void *arg)
{
    const bool local_healthy = arg != NULL;
    lock_wifi_profile_t active = {0}, candidate = {0};
    if (!store_profile(&active, false)) {
        memset(&active, 0, sizeof(active));
        snprintf(active.ssid, sizeof(active.ssid), "%s", CONFIG_LOCK_WIFI_SSID);
        snprintf(active.password, sizeof(active.password), "%s", CONFIG_LOCK_WIFI_PASSWORD);
    }
    esp_err_t error = wifi_start();
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi initialization failed: %s", esp_err_to_name(error));
        lock_ota_boot_check(false);
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "Wi-Fi driver started");
    lan_start();
    lock_ota_boot_check(local_healthy && s_lan != NULL);
    bool testing = false, services_started = false, setup_offered = false;
    bool has_profile = valid_profile(&active);
    if (has_profile) start_profile(&active);
    int64_t now = esp_timer_get_time();
    int64_t deadline = 0, setup_until = 0, offline_since = now;
    int64_t reconnect_at = now + 5000000LL;
    for (;;) {
        if (xQueueReceive(s_profiles, &candidate, pdMS_TO_TICKS(250)) == pdTRUE) {
            vTaskDelay(pdMS_TO_TICKS(400));
            testing = start_profile(&candidate);
            int64_t started = esp_timer_get_time();
            deadline = started + 23000000LL;
            reconnect_at = started + 5000000LL;
            if (!testing) {
                start_profile(&active);
                atomic_store(&s_setup, WIFI_SETUP_FAILED);
            }
        }
        bool connected = (xEventGroupGetBits(s_wifi) & WIFI_READY) != 0;
        now = esp_timer_get_time();
        if (connected) {
            offline_since = now;
            setup_offered = false;
        }
        bool requested = !testing && atomic_exchange(&s_open_requested, false);
        bool automatic = !connected && !setup_offered &&
                         (!has_profile || now - offline_since >= 30000000LL);
        if (s_lan && !testing) {
            if (atomic_load(&s_setup_open)) {
                unsigned state = atomic_load(&s_setup);
                if (requested && (state == WIFI_SETUP_IDLE || state == WIFI_SETUP_FAILED)) {
                    // Keep the same code if a phone has already scanned it.
                    setup_until = now + SETUP_WINDOW_US;
                } else if (requested && state == WIFI_SETUP_CONNECTED) {
                    if (start_setup_ap()) setup_until = now + SETUP_WINDOW_US;
                    else ESP_LOGE(TAG, "Could not restart setup AP");
                }
            } else if (requested || automatic) {
                setup_offered = true;
                if (start_setup_ap()) setup_until = now + SETUP_WINDOW_US;
                else ESP_LOGE(TAG, "Could not start setup AP");
            }
        }
        if (atomic_load(&s_setup_open) && !testing &&
            atomic_load(&s_setup) != WIFI_SETUP_CONNECTING && now >= setup_until) {
            if (esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK) atomic_store(&s_setup_open, false);
        }
        if (connected && !services_started) {
            services_started = true;
            esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG(CONFIG_LOCK_SNTP_SERVER);
            sntp.sync_cb = sntp_synchronized;
            esp_err_t sntp_error = esp_netif_sntp_init(&sntp);
            if (sntp_error != ESP_OK) ESP_LOGW(TAG, "SNTP: %s", esp_err_to_name(sntp_error));
            if (strncmp(CONFIG_LOCK_RELAY_URL, "https://", 8) == 0 && valid_token(CONFIG_LOCK_RELAY_TOKEN) &&
                xTaskCreate(relay_task, "lock_relay", 11264, NULL, 3, NULL) != pdPASS) {
                ESP_LOGE(TAG, "Relay task allocation failed");
            }
        }
        if (testing && connected) {
            wifi_ap_record_t ap;
            if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK &&
                strncmp((const char *)ap.ssid, candidate.ssid, sizeof(ap.ssid)) == 0) {
                testing = false;
                if (store_profile(&candidate, true)) {
                    active = candidate;
                    has_profile = true;
                    setup_until = now + 60000000LL;
                    atomic_store(&s_setup, WIFI_SETUP_CONNECTED);
                } else {
                    start_profile(&active);
                    atomic_store(&s_setup, WIFI_SETUP_FAILED);
                }
            }
        }
        if (testing && now >= deadline) {
            testing = false;
            start_profile(&active);
            atomic_store(&s_setup, WIFI_SETUP_FAILED);
        } else if (!connected && now >= reconnect_at) {
            if (valid_profile(testing ? &candidate : &active)) esp_wifi_connect();
            reconnect_at = now + 5000000LL;
        }
    }
}

bool Cloud_Start(bool local_healthy)
{
    s_profiles = xQueueCreate(1, sizeof(lock_wifi_profile_t));
    if (!s_profiles) return false;
    s_wifi = xEventGroupCreate();
    if (s_wifi == NULL) {
        ESP_LOGE(TAG, "Wi-Fi event allocation failed");
        vQueueDelete(s_profiles);
        return false;
    }
    for (int i = 0; i < NET_SOURCE_COUNT; i++) {
        s_results[i] = xQueueCreate(1, sizeof(net_result_t));
        if (s_results[i] == NULL) {
            ESP_LOGE(TAG, "Network result queue allocation failed");
            for (int j = 0; j < i; j++) vQueueDelete(s_results[j]);
            vEventGroupDelete(s_wifi);
            vQueueDelete(s_profiles);
            return false;
        }
    }
    if (xTaskCreate(network_task, "lock_wifi", 10240, local_healthy ? (void *)1 : NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Wi-Fi task allocation failed");
        for (int i = 0; i < NET_SOURCE_COUNT; i++) vQueueDelete(s_results[i]);
        vEventGroupDelete(s_wifi);
        vQueueDelete(s_profiles);
        return false;
    }
    return true;
}
