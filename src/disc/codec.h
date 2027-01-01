/* The codecs of a compressed disc image. Every decoder fills its output exactly or refuses the data. */
#ifndef DISC_CODEC_H
#define DISC_CODEC_H

#include "core/common.h"

/* Bits from the high one on. */
typedef struct {
    Bytes data;
    size_t at; /* in bits */
} HighBits;

/* Reads up to 32 bits. */
[[nodiscard]] uint32_t high_bits(HighBits *bits, unsigned count);
[[nodiscard]] int32_t high_signed(HighBits *bits, unsigned count);

/* Raw LZMA1 with lc 3, lp 0 and pb 2: no header and no end mark. The output is also the dictionary. */
void lzma_unpack(Bytes in, uint8_t *out, size_t size);
/* FLAC frames of 16 bit stereo with no stream header. The samples come out big endian. Answers the bytes of the input that they took. */
[[nodiscard]] size_t flac_unpack(Bytes in, uint8_t *out, size_t size);
/* 256 codes, whose widths stand before the stream. */
void huffman_unpack(Bytes in, uint8_t *out, size_t size);
/* Raw deflate. */
void deflate_unpack(Bytes in, uint8_t *out, size_t size);

typedef struct {
    uint32_t state[5];
    uint64_t length;
    uint8_t block[64];
} Sha1;
void sha1_start(Sha1 *hash);
void sha1_add(Sha1 *hash, const uint8_t *data, size_t size);
void sha1_end(Sha1 *hash, uint8_t out[static 20]);

#endif
