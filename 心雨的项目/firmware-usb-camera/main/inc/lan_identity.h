#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t cert_len, key_len;
    uint8_t cert[768], key[768];
    uint8_t token[32], fingerprint[32];
} lan_identity_t;

bool lan_identity_load(lan_identity_t *identity);
