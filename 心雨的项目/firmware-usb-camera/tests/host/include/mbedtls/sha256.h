#pragma once
#include <stddef.h>
#include <stdint.h>

int mbedtls_sha256(const unsigned char *input, size_t size, unsigned char *output, int is224);
