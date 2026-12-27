/* Indexed sets, tables and packed blocks, the containers of the cartridge banks. All numbers are big endian. */
#ifndef CORE_SETS_H
#define CORE_SETS_H

#include "core/common.h"

typedef struct {
    size_t start, end;
} Span;

typedef struct {
    Span *items;
    size_t count;
} Spans;

/* The byte ranges of the members of the set at a place: a count, count + 1 offsets, then the members. */
[[nodiscard]] Spans spans(Bytes data, size_t at);
/* The range of one member, which has to be there. */
[[nodiscard]] Span span_at(const Spans *list, size_t index, const char *what);
/* The bytes of a member, unpacked when it is packed. */
[[nodiscard]] Bytes plain(Bytes data);
/* The members of a set that may itself be packed. The members are not unpacked. */
[[nodiscard]] BytesList members(Bytes data);
/* One member of a list, which has to be there. */
[[nodiscard]] Bytes member(const BytesList *list, size_t index);

/* The rows of a table: the stride, the count, then the rows. With planes the bytes lie in one plane for each byte of the row.
 * The length cannot tell the two forms apart, so the caller has to know. Up to 7 zero bytes may follow, or exactly tail bytes
 * of any value. */
[[nodiscard]] BytesList table(Bytes data, size_t stride, bool planes, size_t tail);
/* The rows of a table that may be packed. A table of no rows is eight zero bytes. */
[[nodiscard]] BytesList rows(Bytes raw, size_t stride);

/* A Rob Northen block of method 1 or 2. Both checksums are verified, so a wrong byte never leaves it. */
[[nodiscard]] Bytes rnc_unpack(Bytes block);
[[nodiscard]] unsigned rnc_crc(Bytes data);

#endif
