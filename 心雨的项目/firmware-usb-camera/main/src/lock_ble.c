#include "lock_ble.h"
#include "sdkconfig.h"
#if CONFIG_BT_NIMBLE_ENABLED
#include <string.h>
#include "door_sensor.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "mbedtls/gcm.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "phone_service.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define LOCK_UUID(last) BLE_UUID128_INIT(last, 0xcb, 0x9f, 0xcd, 0xb4, 0x31, 0x2e, 0x8b, 0xbd, 0x4a, 0x0e, 0x0a, 0x22, 0x14, 0x91, 0xe0)
#define NONCE_SIZE 12
#define TAG_SIZE 16
static const ble_uuid128_t service = LOCK_UUID(0xc0);
static const ble_uuid128_t challenge_uuid = LOCK_UUID(0xc1);
static const ble_uuid128_t unlock_uuid = LOCK_UUID(0xc2);
static const ble_uuid128_t receipt_uuid = LOCK_UUID(0xc3);
static const ble_uuid128_t door_receipt_uuid = LOCK_UUID(0xc4);
static const uint8_t request_domain[] = "Xinyu BLE unlock v1";
static const uint8_t receipt_domain[] = "Xinyu BLE receipt v1";
static const uint8_t binding_domain[] = "Xinyu BLE binding v1";
static const char *TAG = "lock_ble";
static uint8_t s_addr_type, s_key[32];
static uint8_t s_binding_data[16 + 8];
static uint8_t s_client[PHONE_CLIENT_BYTES];
static const uint8_t s_operation[PHONE_OPERATION_BYTES];
static int64_t s_expires;
static bool s_consumed;
static uint8_t s_submit;

enum { CHALLENGE, UNLOCK, RECEIPT, DOOR_RECEIPT };
static int access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    const int characteristic = (int)(intptr_t)arg;
    if (characteristic == CHALLENGE) {
        if (s_consumed || esp_timer_get_time() >= s_expires) return BLE_ATT_ERR_UNLIKELY;
        return os_mbuf_append(ctxt->om, s_client, NONCE_SIZE) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }

    if (characteristic == UNLOCK) {
        const uint16_t length = OS_MBUF_PKTLEN(ctxt->om);
        if (length < NONCE_SIZE + TAG_SIZE + 6 || length > NONCE_SIZE + TAG_SIZE + 15)
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if (s_consumed || esp_timer_get_time() >= s_expires) return BLE_ATT_ERR_UNLIKELY;
        uint8_t encrypted[NONCE_SIZE + TAG_SIZE + 15], pin[15];
        if (os_mbuf_copydata(ctxt->om, 0, length, encrypted)) return BLE_ATT_ERR_UNLIKELY;
        const size_t pin_length = length - TAG_SIZE - NONCE_SIZE;
        uint8_t aad[sizeof(request_domain) - 1 + NONCE_SIZE];
        memcpy(aad, request_domain, sizeof(request_domain) - 1);
        memcpy(aad + sizeof(request_domain) - 1, s_client, NONCE_SIZE);
        mbedtls_gcm_context gcm;
        mbedtls_gcm_init(&gcm);
        int err = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, s_key, 256);
        if (!err) {
            err = mbedtls_gcm_auth_decrypt(&gcm, pin_length, encrypted, NONCE_SIZE, aad, sizeof(aad),
                                           encrypted + NONCE_SIZE + pin_length, TAG_SIZE,
                                           encrypted + NONCE_SIZE, pin);
        }
        mbedtls_gcm_free(&gcm);
        if (err) {
            mbedtls_platform_zeroize(pin, sizeof(pin));
            return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
        }
        s_consumed = true;
        uint8_t packet[PHONE_PACKET_MAX] = {PHONE_VERSION, 1, PHONE_UNLOCK_PIN};
        memcpy(packet + 3, pin, pin_length);
        mbedtls_platform_zeroize(pin, sizeof(pin));
        s_submit = phone_submit_ble(s_client, s_operation, packet, 3 + pin_length);
        mbedtls_platform_zeroize(packet, sizeof(packet));
        return 0;
    }

    if (!s_consumed) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    uint8_t packet[PHONE_PACKET_MAX], size = 0;
    phone_status_t status = s_submit;
    if (status == PHONE_OK) status = phone_result(s_client, s_operation, packet, &size);
    uint8_t reply[1 + NONCE_SIZE + 3 + TAG_SIZE] = {1};
    if (status == PHONE_PENDING) {
        return os_mbuf_append(ctxt->om, reply, 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    uint8_t door = door_sensor_state();
    uint8_t plain[3] = {(uint8_t)(status == PHONE_OK ? (size >= 3 ? packet[2] : PHONE_ERROR) : status),
                        (uint8_t)(status == PHONE_OK && size == 4 ? packet[3] : 0),
                        door == 2 && door_sensor_ajar() ? DOOR_OPEN_TOO_LONG : door};
    const size_t plain_size = characteristic == DOOR_RECEIPT ? 3 : 2;
    uint8_t aad[sizeof(receipt_domain) - 1 + NONCE_SIZE];
    memcpy(aad, receipt_domain, sizeof(receipt_domain) - 1);
    memcpy(aad + sizeof(receipt_domain) - 1, s_client, NONCE_SIZE);
    esp_fill_random(reply + 1, NONCE_SIZE);
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int err = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, s_key, 256);
    if (!err) {
        err = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, plain_size,
                                        reply + 1, NONCE_SIZE, aad, sizeof(aad), plain,
                                        reply + 1 + NONCE_SIZE, TAG_SIZE,
                                        reply + 1 + NONCE_SIZE + plain_size);
    }
    mbedtls_gcm_free(&gcm);
    if (err) return BLE_ATT_ERR_UNLIKELY;
    reply[0] = 0;
    return os_mbuf_append(ctxt->om, reply, 1 + NONCE_SIZE + plain_size + TAG_SIZE) == 0 ?
           0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

static const struct ble_gatt_chr_def characteristics[] = {
    {.uuid = &challenge_uuid.u, .access_cb = access, .arg = (void *)CHALLENGE, .flags = BLE_GATT_CHR_F_READ},
    {.uuid = &unlock_uuid.u, .access_cb = access, .arg = (void *)UNLOCK, .flags = BLE_GATT_CHR_F_WRITE},
    {.uuid = &receipt_uuid.u, .access_cb = access, .arg = (void *)RECEIPT, .flags = BLE_GATT_CHR_F_READ},
    {.uuid = &door_receipt_uuid.u, .access_cb = access, .arg = (void *)DOOR_RECEIPT, .flags = BLE_GATT_CHR_F_READ},
    {0},
};
static const struct ble_gatt_svc_def services[] = {
    {.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &service.u, .characteristics = characteristics},
    {0},
};

static void advertise(void);
static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (event->type == BLE_GAP_EVENT_CONNECT && event->connect.status == 0) {
        esp_fill_random(s_client, NONCE_SIZE);
        s_expires = esp_timer_get_time() + 20000000LL;
        s_consumed = false;
        s_submit = PHONE_INVALID;
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT || event->type == BLE_GAP_EVENT_ADV_COMPLETE ||
               event->type == BLE_GAP_EVENT_CONNECT) {
        advertise();
    }
    return 0;
}

static void advertise(void)
{
    struct ble_hs_adv_fields fields = {
        .flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .uuids128 = &service, .num_uuids128 = 1, .uuids128_is_complete = 1,
    };
    struct ble_hs_adv_fields scan_response = {
        .svc_data_uuid128 = s_binding_data, .svc_data_uuid128_len = sizeof(s_binding_data),
    };
    int err = ble_gap_adv_set_fields(&fields);
    if (!err) err = ble_gap_adv_rsp_set_fields(&scan_response);
    struct ble_gap_adv_params params = {.conn_mode = BLE_GAP_CONN_MODE_UND,
                                        .disc_mode = BLE_GAP_DISC_MODE_GEN};
    if (!err) err = ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (err) ESP_LOGW(TAG, "Advertising failed: %d", err);
    else ESP_LOGI(TAG, "BLE unlock advertising");
}

static void sync_host(void)
{
    if (!ble_hs_util_ensure_addr(0) && !ble_hs_id_infer_auto(0, &s_addr_type)) advertise();
}
static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

void lock_ble_start(const uint8_t key[32])
{
    static bool started;
    if (started) return;
    started = true;
    memcpy(s_key, key, sizeof(s_key));
    uint8_t digest[32], material[sizeof(binding_domain) - 1 + sizeof(s_key)];
    memcpy(material, binding_domain, sizeof(binding_domain) - 1);
    memcpy(material + sizeof(binding_domain) - 1, key, sizeof(s_key));
    int hash_error = mbedtls_sha256(material, sizeof(material), digest, 0);
    mbedtls_platform_zeroize(material, sizeof(material));
    if (hash_error) {
        ESP_LOGE(TAG, "Unable to derive BLE identity");
        return;
    }
    memcpy(s_binding_data, service.value, 16);
    memcpy(s_binding_data + 16, digest, 8);
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NimBLE unavailable: %s", esp_err_to_name(err));
        return;
    }
    ble_hs_cfg.sync_cb = sync_host;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_svc_gap_device_name_set("Xinyu Lock");
    if (!rc) rc = ble_gatts_count_cfg(services);
    if (!rc) rc = ble_gatts_add_svcs(services);
    if (rc) {
        ESP_LOGE(TAG, "GATT registration failed: %d", rc);
        return;
    }
    nimble_port_freertos_init(host_task);
}
#else
void lock_ble_start(const uint8_t key[32]) { (void)key; }
#endif
