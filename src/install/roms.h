/* Tells which game a file of the user holds, and which characters come from it. The digest of the image decides and never its name. */
#ifndef INSTALL_ROMS_H
#define INSTALL_ROMS_H

#include "core/pack.h"
#include "install/line.h"

enum { ROM_REASON = 256, ROM_CHARACTERS = 32, ROM_NAME = 32 };

typedef struct {
    char path[PATH_ROOM];
    const Converter *converter; /* NULL for a file that no game takes */
    char reason[ROM_REASON];    /* why no game takes it */
    size_t character_count;
    char characters[ROM_CHARACTERS][ROM_NAME]; /* in menu order */
} Rom;

/* Reads a file for the games that this program knows. It never refuses: a file that cannot be read has a reason. */
void rom_read(const char *path, Rom *out);
/* The same for a list of games. */
void rom_read_for(const Converter *const *games, size_t count, const char *path, Rom *out);

#endif
