#include "lock_ota.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "mbedtls/pk.h"
#include "mbedtls/sha256.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static atomic_uchar s_status;

uint8_t lock_ota_status(void) { return atomic_load(&s_status); }

bool lock_ota_supported(void)
{
#ifdef LOCK_OTA_SIGNED
    return true;
#else
    return false;
#endif
}

void lock_ota_boot_check(bool healthy)
{
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) return;
    if (healthy && esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        atomic_store(&s_status, LOCK_OTA_CONFIRMED);
    } else {
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
}

#ifdef LOCK_OTA_SIGNED
extern const uint8_t ota_public_start[] asm("_binary_ota_public_pem_start");
extern const uint8_t ota_public_end[] asm("_binary_ota_public_pem_end");

static bool newer_version(const char *candidate)
{
    unsigned next[3], current[3];
    char extra;
    if (sscanf(candidate, "%5u.%5u.%5u%c", &next[0], &next[1], &next[2], &extra) != 3 ||
        sscanf(esp_app_get_description()->version, "%5u.%5u.%5u%c",
               &current[0], &current[1], &current[2], &extra) != 3) return false;
    for (unsigned i = 0; i < 3; ++i) {
        if (next[i] != current[i]) return next[i] > current[i];
    }
    return false;
}

static int decode_hex(const char *text, uint8_t *out, size_t capacity)
{
    size_t length = strlen(text);
    if (!length || length % 2 || length / 2 > capacity ||
        strspn(text, "0123456789abcdef") != length) return -1;
    for (size_t i = 0; i < length / 2; i++) {
        unsigned a = text[2*i], b = text[2*i+1];
        out[i] = ((a <= '9' ? a-'0' : a-'a'+10) << 4) | (b <= '9' ? b-'0' : b-'a'+10);
    }
    return length / 2;
}

static bool verify_manifest(const char *manifest, char version[24], uint8_t expected[32])
{
    char hash[65], signature[161], extra;
    if (sscanf(manifest, "%23[0-9.] %64[0-9a-f] %160[0-9a-f] %c",
               version, hash, signature, &extra) != 3 ||
        !newer_version(version) || decode_hex(hash, expected, 32) != 32) return false;
    uint8_t sig[80], digest[32];
    int sig_len = decode_hex(signature, sig, sizeof(sig));
    if (sig_len <= 0) return false;
    char signed_text[96];
    int n = snprintf(signed_text, sizeof(signed_text), "%s %s\n", version, hash);
    if (n <= 0 || n >= sizeof(signed_text) ||
        mbedtls_sha256((const uint8_t *)signed_text, n, digest, 0) != 0) return false;
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    int rc = mbedtls_pk_parse_public_key(&key, ota_public_start, ota_public_end - ota_public_start);
    if (!rc && mbedtls_pk_can_do(&key, MBEDTLS_PK_ECDSA)) {
        rc = mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, digest, sizeof(digest), sig, sig_len);
    } else {
        rc = -1;
    }
    mbedtls_pk_free(&key);
    return rc == 0;
}

static esp_http_client_handle_t open_download(const char *origin, const char *path,
                                               const char *token, int64_t *length)
{
    char url[320], authorization[72];
    int n = snprintf(url, sizeof(url), "%s%s", origin, path);
    if (n <= 0 || n >= sizeof(url)) return NULL;
    snprintf(authorization, sizeof(authorization), "Bearer %s", token);
    const esp_http_client_config_t cfg = {
        .url = url, .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 6000, .disable_auto_redirect = true,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return NULL;
    if (esp_http_client_set_header(client, "Authorization", authorization) == ESP_OK &&
        esp_http_client_open(client, 0) == ESP_OK) {
        *length = esp_http_client_fetch_headers(client);
        if (*length > 0 && esp_http_client_get_status_code(client) == 200) return client;
    }
    esp_http_client_cleanup(client);
    return NULL;
}

static bool install(const char *origin, const char *token)
{
    int64_t length;
    esp_http_client_handle_t client = open_download(origin, "/v1/device/ota/manifest", token, &length);
    if (!client) return false;
    char manifest[256];
    int read = length < sizeof(manifest) ? esp_http_client_read_response(client, manifest, length) : -1;
    esp_http_client_cleanup(client);
    if (read != length) return false;
    manifest[read] = '\0';

    char version[24];
    uint8_t expected[32], digest[32];
    if (!verify_manifest(manifest, version, expected)) return false;
    const esp_partition_t *target = esp_ota_get_next_update_partition(NULL);
    if (!target) return false;
    client = open_download(origin, "/v1/device/ota/image", token, &length);
    if (!client) return false;

    esp_ota_handle_t handle = 0;
    bool writing = length <= target->size && esp_ota_begin(target, length, &handle) == ESP_OK;
    bool ok = writing;
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    if (ok) ok = mbedtls_sha256_starts(&hash, 0) == 0;
    uint8_t buffer[2048];
    int64_t total = 0;
    int64_t deadline = esp_timer_get_time() + 180000000LL;
    while (ok && total < length) {
        int want = length - total < sizeof(buffer) ? (int)(length - total) : sizeof(buffer);
        if (esp_timer_get_time() >= deadline) { ok = false; break; }
        read = esp_http_client_read(client, (char *)buffer, want);
        ok = read > 0 && mbedtls_sha256_update(&hash, buffer, read) == 0 &&
             esp_ota_write(handle, buffer, read) == ESP_OK;
        if (ok) total += read;
    }
    if (ok) ok = mbedtls_sha256_finish(&hash, digest) == 0 && memcmp(expected, digest, sizeof(digest)) == 0;
    mbedtls_sha256_free(&hash);
    esp_http_client_cleanup(client);
    if (!ok) {
        if (writing) esp_ota_abort(handle);
        return false;
    }
    if (esp_ota_end(handle) != ESP_OK) return false;
    esp_app_desc_t image;
    return esp_ota_get_partition_description(target, &image) == ESP_OK &&
           strcmp(image.project_name, esp_app_get_description()->project_name) == 0 &&
           strcmp(image.version, version) == 0 && esp_ota_set_boot_partition(target) == ESP_OK;
}
#endif

bool lock_ota_install(const char *relay_origin, const char *device_token)
{
#ifdef LOCK_OTA_SIGNED
    atomic_store(&s_status, LOCK_OTA_INSTALLING);
    bool ok = install(relay_origin, device_token);
    atomic_store(&s_status, ok ? LOCK_OTA_RESTARTING : LOCK_OTA_FAILED);
    if (!ok) ESP_LOGW("LOCK_OTA", "OTA image was rejected or the download failed");
    return ok;
#else
    (void)relay_origin;
    (void)device_token;
    return false;
#endif
}
