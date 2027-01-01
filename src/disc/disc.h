/* A disc that the user owns: a MAME CHD version 5 image of one plain data track, and the ISO 9660 files on it.
 *
 * Every hunk is checked against its CRC in the map. disc_verify also proves the whole image against the SHA-1 of the header. */
#ifndef DISC_DISC_H
#define DISC_DISC_H

#include "core/common.h"

enum { DISC_SECTOR = 2048 };

typedef struct {
    const char *path; /* exact, with / and without the version */
    uint32_t sector, size;
} DiscFile;

typedef struct Disc Disc;

/* Opens the image. Its file stays open until disc_close, or until disc_close_all closes every one. */
[[nodiscard]] Disc *disc_open(const char *path);
void disc_close(Disc *disc);
void disc_close_all(void);
/* Reads every hunk, checks the SHA-1 of the header and answers the SHA-256 of the data track. */
[[nodiscard]] const char *disc_verify(Disc *disc);
/* The SHA-256 of the image file, and its size. */
[[nodiscard]] const char *disc_digest(Disc *disc, uint64_t *size);

/* The file at a path, or NULL. */
[[nodiscard]] const DiscFile *disc_find(const Disc *disc, const char *path);
/* A range of a file. */
[[nodiscard]] Bytes disc_read(Disc *disc, const char *path, size_t start, size_t end);
[[nodiscard]] Bytes disc_read_file(Disc *disc, const char *path);

/* The check of the hunks and of the map. */
[[nodiscard]] unsigned disc_crc(Bytes data);

#endif
