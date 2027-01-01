/* ZIP files: reads stored and deflated members, writes stored ones. */
#ifndef CORE_ZIP_H
#define CORE_ZIP_H

#include "core/common.h"

typedef struct {
    const char *name;
    Bytes data;
} ZipFile;

typedef struct {
    ZipFile *items;
    size_t count, room;
} ZipFiles;

/* The files of an archive, unpacked and checked against their CRC. Folders are left out. */
[[nodiscard]] ZipFiles zip_read(Bytes archive);
/* How many files an archive holds. */
[[nodiscard]] size_t zip_count(Bytes archive);
/* One file of an archive that zip_write made, without reading the rest of it. */
[[nodiscard]] Bytes zip_peek(const char *path, const char *name);
/* An archive with the files in the given order, stored, with one fixed date. Equal input gives equal bytes. */
[[nodiscard]] Bytes zip_write(const ZipFiles *files);

#endif
