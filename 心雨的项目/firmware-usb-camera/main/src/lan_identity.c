#include "lan_identity.h"
#include "esp_random.h"
#include "mbedtls/bignum.h"
#include "mbedtls/ecp.h"
#include "mbedtls/pk.h"
#include "mbedtls/sha256.h"
#include "mbedtls/x509_crt.h"
#include "nvs.h"
#include <string.h>

static int random_bytes(void *context, unsigned char *out, size_t len)
{
    (void)context;
    esp_fill_random(out, len);
    return 0;
}

static bool generate_identity(lan_identity_t *identity)
{
    memset(identity, 0, sizeof(*identity));
    mbedtls_pk_context key;
    mbedtls_x509write_cert cert;
    mbedtls_pk_init(&key);
    mbedtls_x509write_crt_init(&cert);
    int rc = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
    if (!rc) rc = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key), random_bytes, NULL);
    mbedtls_x509write_crt_set_version(&cert, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&cert, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&cert, &key);
    mbedtls_x509write_crt_set_issuer_key(&cert, &key);
    uint8_t serial[16];
    esp_fill_random(serial, sizeof(serial));
    serial[0] = (serial[0] & 0x7f) | 1;
    if (!rc) rc = mbedtls_x509write_crt_set_serial_raw(&cert, serial, sizeof(serial));
    if (!rc) rc = mbedtls_x509write_crt_set_subject_name(&cert, "CN=Xinyu Lock");
    if (!rc) rc = mbedtls_x509write_crt_set_issuer_name(&cert, "CN=Xinyu Lock");
    if (!rc) rc = mbedtls_x509write_crt_set_validity(&cert, "20240101000000", "20491231235959");
    int cert_len = rc ? rc : mbedtls_x509write_crt_der(&cert, identity->cert, sizeof(identity->cert),
                                                      random_bytes, NULL);
    int key_len = cert_len < 0 ? cert_len : mbedtls_pk_write_key_der(&key, identity->key, sizeof(identity->key));
    mbedtls_x509write_crt_free(&cert);
    mbedtls_pk_free(&key);
    if (cert_len <= 0 || key_len <= 0) return false;
    memmove(identity->cert, identity->cert + sizeof(identity->cert) - cert_len, cert_len);
    memmove(identity->key, identity->key + sizeof(identity->key) - key_len, key_len);
    identity->cert_len = cert_len;
    identity->key_len = key_len;
    esp_fill_random(identity->token, sizeof(identity->token));
    return mbedtls_sha256(identity->cert, identity->cert_len, identity->fingerprint, 0) == 0;
}

bool lan_identity_load(lan_identity_t *identity)
{
    nvs_handle_t nvs;
    if (nvs_open("lock_net", NVS_READWRITE, &nvs) != ESP_OK) return false;
    size_t length = sizeof(*identity);
    esp_err_t rc = nvs_get_blob(nvs, "lan_v1", identity, &length);
    bool ok = rc == ESP_OK && length == sizeof(*identity) &&
              identity->cert_len > 0 && identity->cert_len <= sizeof(identity->cert) &&
              identity->key_len > 0 && identity->key_len <= sizeof(identity->key);
    if (rc == ESP_ERR_NVS_NOT_FOUND && generate_identity(identity)) {
        ok = nvs_set_blob(nvs, "lan_v1", identity, sizeof(*identity)) == ESP_OK && nvs_commit(nvs) == ESP_OK;
    }
    nvs_close(nvs);
    return ok;
}
