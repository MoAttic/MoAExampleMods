/* Finds the images of the player whose packs are missing or out of date, and puts those packs into the user folder of a game. */
#ifndef INSTALL_INSTALL_H
#define INSTALL_INSTALL_H

#include "core/pack.h"
#include "install/ledger.h"
#include "moa_example_mods.h"

/* The games that this library takes characters from. */
[[nodiscard]] const Converter *const *converters(size_t *count);
/* The converter of a pack id, which has to be offered. */
[[nodiscard]] const Converter *converter_find(const char *id);

/* The games of an install, and how a pack is made. The tests have made ones. */
typedef struct {
    const Converter *const *games;
    size_t count;
    Bytes (*build)(const Converter *game, const char *source);
    const char *build_id; /* what the manifest of a pack that is up to date names */
    Ledger *ledger;       /* counts each pack before it is installed and refuses one whose counts fell, or NULL */
} Shelf;
/* The games of this library. */
[[nodiscard]] const Shelf *shelf_here(void);

/* Writes the archive to packs/<id>/<id>.<ending> in one step and answers the path. A folder that holds the pack with the other ending is
 * refused. Nothing else in the folder is touched. */
[[nodiscard]] const char *pack_install(const Converter *game, Bytes archive, const char *user);

/* The calls of moa_example_mods.h for a shelf. */
[[nodiscard]] MoaModsStatus shelf_scan(const Shelf *shelf, const MoaModsFolders *folders, MoaModsProgressFn progress, void *context,
                                       MoaModsScan *out);
[[nodiscard]] MoaModsStatus shelf_install(const Shelf *shelf, const MoaModsFolders *folders, MoaModsScan *scan, MoaModsProgressFn progress,
                                          void *context);
/* Writes the counts of every pack that the baseline of the ledger names to a file. Call it after the install. A pack that was up to date
 * before is counted as it is installed. One that is neither counted nor installed is refused, and then no file is written. */
[[nodiscard]] MoaModsStatus shelf_report(const Shelf *shelf, const char *user, const char *path, char message[static MOA_MODS_MESSAGE_BYTES]);
[[nodiscard]] MoaModsStatus shelf_identify(const Shelf *shelf, const char *path, MoaModsRom *out);

#endif
