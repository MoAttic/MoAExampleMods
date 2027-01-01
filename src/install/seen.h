/* What the files of the player hold, and the memory of it, so that a disc is not hashed at every start. */
#ifndef INSTALL_SEEN_H
#define INSTALL_SEEN_H

#include "core/system.h"

/* The digest of the cartridge or disc image in a file, or "-" for a file that is none. For a cartridge it is that of its big endian form,
 * also out of a ZIP archive. Refused when the file cannot be read or the host stops the work. */
[[nodiscard]] const char *image_digest(const char *path, const FileFacts *facts);

typedef struct {
    uint64_t size;
    int64_t changed;
    const char *digest, *path;
} SeenFile;
typedef struct {
    SeenFile *items;
    size_t count, room;
} Seen;

/* The memory of a user folder. One that is not there or that this library did not write is empty. */
[[nodiscard]] Seen seen_read(const char *user);
/* The digest of a file that has not changed since, or NULL. */
[[nodiscard]] const char *seen_find(const Seen *seen, const char *path, const FileFacts *facts);
void seen_write(const Seen *seen, const char *user);

/* Writes a file beside its place and then puts it there, so that no reader finds a part of it. */
void write_in_one_step(const char *target, Bytes data);

#endif
