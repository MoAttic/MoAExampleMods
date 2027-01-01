/* The files of the machine. Every path is UTF-8 on every system, and what cannot be done is refused with the path and the reason. */
#ifndef CORE_SYSTEM_H
#define CORE_SYSTEM_H

#include <stdio.h>

#include "core/common.h"

typedef struct {
    bool folder; /* or a regular file */
    uint64_t size;
    int64_t changed; /* when it was written last, in the unit of the system */
} FileFacts;

typedef enum { FILE_TO_READ, FILE_TO_WRITE } FileUse;
/* The open file, whose bytes are taken as they are. */
[[nodiscard]] FILE *file_open(const char *path, FileUse use);
/* Goes to a place in a file, also past two gigabytes. */
void file_seek(FILE *file, uint64_t at);
/* False when there is neither a regular file nor a folder. */
[[nodiscard]] bool file_facts(const char *path, FileFacts *out);
/* Puts a file in the place of another in one step. One that cannot go there is deleted. */
void file_put_over(const char *fresh, const char *target);
void file_delete(const char *path);

/* Makes a folder that may be there already. */
void folder_make(const char *path);
typedef struct {
    const char **items;
    size_t count, room;
} Names;
/* The names of the regular files in a folder in the order of their bytes. A folder that cannot be read has none, and a name that starts
 * with a dot is left out. */
[[nodiscard]] Names folder_files(const char *folder);

#endif
