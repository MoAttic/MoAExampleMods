/* What the files of the player hold, and the memory of it, so that a disc is not hashed at every start. */
#ifndef INSTALL_SEEN_H
#define INSTALL_SEEN_H

#include "core/system.h"

/* What a file of the player holds. The key is that of an Edition: of a cartridge the digest of its big endian form, and of a disc the mark of
 * its volume, which reads few sectors. */
typedef struct {
    const char *key;  /* "-" for a file that is no image */
    const char *cart; /* the id that a cartridge holds, such as NTUP, or NULL */
    int revision;
    const char *volume; /* of a disc, or NULL */
    const char *boot;   /* the boot program of a disc, or NULL */
} ImageFacts;
/* Looks at a file, also inside a ZIP archive. Refused when the host stops the work. */
[[nodiscard]] ImageFacts image_look(const char *path);

typedef struct {
    uint64_t size;
    int64_t changed;
    const char *digest, *boot, *path; /* boot is "-" for a file without a boot program */
} SeenFile;
typedef struct {
    SeenFile *items;
    size_t count, room;
} Seen;

/* The memory of a user folder. One that is not there or that this library did not write is empty. */
[[nodiscard]] Seen seen_read(const char *user);
/* The memory of a file that has not changed since, or NULL. */
[[nodiscard]] const SeenFile *seen_find(const Seen *seen, const char *path, const FileFacts *facts);
void seen_write(const Seen *seen, const char *user);

/* Writes a file beside its place and then puts it there, so that no reader finds a part of it. */
void write_in_one_step(const char *target, Bytes data);

#endif
