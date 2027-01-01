/* Deflate streams (RFC 1951) and the CRC-32 that ZIP and PNG files carry. */
#ifndef CORE_DEFLATE_H
#define CORE_DEFLATE_H

#include "core/common.h"

/* Adds bytes to a CRC-32, which starts at 0. */
[[nodiscard]] uint32_t crc32_add(uint32_t crc, Bytes data);

/* Unpacks a stream into a room and answers how many bytes it gave. used receives the bytes of the stream, or is NULL. False for a stream
 * that is damaged, that ends early or that gives more than the room holds. */
[[nodiscard]] bool deflate_read(Bytes stream, uint8_t *out, size_t room, size_t *made, size_t *used);

/* Packs bytes into one stream. Equal input gives equal bytes on every machine. */
[[nodiscard]] Bytes deflate_write(Bytes data);

#endif
