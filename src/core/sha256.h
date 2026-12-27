/* SHA-256 (FIPS 180-4). */
#ifndef CORE_SHA256_H
#define CORE_SHA256_H

#include "core/common.h"

typedef struct {
    uint32_t state[8];
    uint64_t length;
    uint8_t block[64];
} Sha256;

void sha256_start(Sha256 *hash);
void sha256_add(Sha256 *hash, const void *data, size_t size);
/* Writes the 32 bytes of the digest. The hash is used up. */
void sha256_end(Sha256 *hash, uint8_t out[static 32]);
/* A digest as 64 lower case hex digits. */
[[nodiscard]] const char *hex_text(const uint8_t digest[static 32]);
/* The digest of the bytes as 64 lower case hex digits. */
[[nodiscard]] const char *sha256_text(Bytes bytes);

#endif
