/* The user's own source image. Its identity is its SHA-256 and never its file name. */
#ifndef CORE_IMAGE_H
#define CORE_IMAGE_H

#include "core/json.h"

/* A disc is read in parts, a cartridge is in memory as a whole. */
typedef struct {
    Bytes data; /* of a cartridge in big endian order, empty for a disc */
    const char *sha256;
    Json *identity;
    void *disc;
} Source;

/* Reads a file as a whole. */
[[nodiscard]] Bytes read_file(const char *path);
/* A cartridge image, plain or as the one file of a ZIP archive, in any of the three dump orders. */
[[nodiscard]] Source load_n64(const char *path);
/* The same from the bytes of the file. */
[[nodiscard]] Source open_n64(Bytes raw);
[[nodiscard]] Source n64_source(Bytes raw);
/* The cartridge image in big endian order. */
[[nodiscard]] Bytes to_z64(Bytes raw);

typedef struct {
    const char *name;
    int64_t value;
} Where;

/* The provenance row of a byte range. where adds numbers of the source, such as its slot and index. */
[[nodiscard]] Json *source_span_of(const Source *source, size_t start, size_t end, const Where *where, size_t count);
#define SOURCE_SPAN(source, start, end, ...)                          \
    source_span_of((source), (start), (end), (const Where[]){__VA_ARGS__}, \
                   sizeof((const Where[]){__VA_ARGS__}) / sizeof(Where))

#endif
