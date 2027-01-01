/* Deflate streams (RFC 1951) and the CRC-32 that ZIP and PNG files carry. */
#ifndef CORE_DEFLATE_H
#define CORE_DEFLATE_H

#include "core/common.h"

/* Adds bytes to a CRC-32, which starts at 0. */
[[nodiscard]] uint32_t crc32_add(uint32_t crc, Bytes data);

/* Unpacks a stream into a room and answers how many bytes it gave. used receives the bytes of the stream, or is NULL. False for a stream
 * that is damaged, that ends early or that gives more than the room holds. */
[[nodiscard]] bool deflate_read(Bytes stream, uint8_t *out, size_t room, size_t *made, size_t *used);

/* A stream that is unpacked in parts, which lets a caller read a file that is larger than its memory. */
enum { INFLATE_FAST = 9, INFLATE_WIDEST = 15, INFLATE_LITERALS = 288, INFLATE_WINDOW = 1 << 15 };
typedef struct {
    uint16_t fast[1 << INFLATE_FAST]; /* symbol and width, or 0 for a longer code */
    uint16_t counts[INFLATE_WIDEST + 1], symbols[INFLATE_LITERALS];
} InflateCode;
typedef enum { INFLATE_BETWEEN = 0, INFLATE_STORED, INFLATE_SYMBOLS, INFLATE_DONE } InflatePhase;
typedef struct {
    Bytes in;
    size_t at;
    Bytes (*feed)(void *context); /* the next part of the stream, empty at its end. NULL for a stream that is there as a whole */
    void *context;
    uint64_t taken; /* bytes of the parts before this one */
    uint64_t held;
    unsigned count; /* bits held */
    uint8_t *out;
    size_t room, made;
    size_t stored, match, back; /* bytes that are left of a stored block, and of a match with its distance */
    InflateCode literals, distances;
    InflatePhase phase;
    bool last, broken;
} Inflater;

/* Starts a stream whose first bits are not part of it. */
void inflate_start(Inflater *r, Bytes (*next)(void *context), void *context, unsigned skip);
/* Unpacks into out from a place up to another and answers how far it came. The INFLATE_WINDOW bytes before the place hold what was unpacked
 * last. It comes less far at the end of the stream, where phase is INFLATE_DONE, with pauses at the end of a block, where it is
 * INFLATE_BETWEEN, and in a damaged stream, where broken is set. */
[[nodiscard]] size_t inflate_some(Inflater *r, uint8_t *out, size_t from, size_t to, bool pauses);
/* The bits of the parts that are used, with those that inflate_start left out. */
[[nodiscard]] uint64_t inflate_place(const Inflater *r);

/* Packs bytes into one stream. Equal input gives equal bytes on every machine. */
[[nodiscard]] Bytes deflate_write(Bytes data);

#endif
