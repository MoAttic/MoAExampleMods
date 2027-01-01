/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Installs packs of characters from the cartridge and disc images in a folder of the player.
 *
 * A host calls moa_mods_scan as it starts, and moa_mods_install when that found something:
 *
 *   MoaModsFolders folders = {.roms = "<user>/roms", .user = "<user>"};
 *   static MoaModsScan scan;
 *   if (moa_mods_scan(&folders, progress, context, &scan) == MOA_MODS_OK && scan.count) {
 *       (void)moa_mods_install(&folders, &scan, progress, context);
 *   }
 *
 * Every retail region and revision of a game makes the same pack, whose output_sha256 tells that. The pack of a game goes to <user>/packs/<id>/<id>.rompack, one stored ZIP that is alone in its folder. It is written beside its place and
 * then put over the old one in one step. <user>/cache/moa_example_mods.seen keeps the digest of each file of the ROM folders by its path,
 * size and time, so a later scan reads only new ones. An image of the player is only read: it is never moved, changed or deleted.
 *
 * Every path is UTF-8 on every system. A call runs on the thread of its caller and starts others only while it works. One call runs at a
 * time, and a second one is refused with MOA_MODS_BUSY. */
#ifndef MOA_EXAMPLE_MODS_H
#define MOA_EXAMPLE_MODS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The games: turok1, turok2, turok3 and gtasa. A scan has at most one row for each. */
enum { MOA_MODS_PACKS = 4, MOA_MODS_PATH_BYTES = 1024, MOA_MODS_MESSAGE_BYTES = 512 };

typedef enum MoaModsStatus {
    MOA_MODS_OK = 0,
    MOA_MODS_INVALID,   /* an argument is missing */
    MOA_MODS_BUSY,      /* another call runs */
    MOA_MODS_STOPPED,   /* the host stopped the work. Installed packs stay, and the other rows still wait */
    MOA_MODS_FAILED,    /* something went wrong, which the message of the scan or of a row tells */
    MOA_MODS_UNKNOWN,   /* the file is no image of one of the games */
    MOA_MODS_UNSUPPORTED, /* it is one, and no pack is made from this release, such as a demo. The message tells why */
    MOA_MODS_DAMAGED      /* it calls itself a release that a pack is made from, and it is no good dump */
} MoaModsStatus;

typedef struct MoaModsFolders {
    const char *roms;       /* its files are looked at, those of the folders in it are not. One that is not there is empty */
    const char *extra_roms; /* a second such folder, or NULL */
    const char *user;       /* the user folder of the game, which has to be there */
} MoaModsFolders;

typedef enum MoaModsState {
    MOA_MODS_PENDING = 0,
    MOA_MODS_INSTALLED,
    MOA_MODS_REFUSED /* with its message */
} MoaModsState;

/* One image that a pack is made from. */
typedef struct MoaModsRom {
    const char *id;     /* of the pack, such as turok1 */
    const char *title;  /* of the game */
    const char *serial; /* of the image, such as NUS-NTUP-EUR */
    char path[MOA_MODS_PATH_BYTES];
    MoaModsState state;
    char pack_path[MOA_MODS_PATH_BYTES]; /* of the installed pack, with its files and its bytes */
    uint32_t assets;
    uint64_t bytes;
    char message[MOA_MODS_MESSAGE_BYTES];
} MoaModsRom;

typedef struct MoaModsScan {
    size_t count; /* images whose pack is missing or out of date */
    MoaModsRom roms[MOA_MODS_PACKS];
    size_t current; /* packs that are installed and up to date */
    char message[MOA_MODS_MESSAGE_BYTES];
} MoaModsScan;

/* The values of MoTechExtractActivity. */
typedef enum MoaModsActivity {
    MOA_MODS_READING = 0,
    MOA_MODS_UNPACKING,
    MOA_MODS_WRITING,
    MOA_MODS_CHECKING,
    MOA_MODS_INDEXING
} MoaModsActivity;

/* One report, by the rules of MoTechExtractProgress: WRITING has a file and a rate and no count, INDEXING has a count and no file, and
 * the others have a file and a count. What an activity lacks is 0 or NULL. */
typedef struct MoaModsProgress {
    const MoaModsRom *rom; /* the image that is installed, or NULL in a scan. A new one is a new row of the screen */
    size_t row, rows;
    MoaModsActivity activity;
    const char *file; /* printable ASCII, until the callback returns */
    uint32_t done, total; /* while UNPACKING total is done, since nobody knows how many files follow */
    double rate;    /* megabytes in a second */
    float fraction; /* of the whole call, from 0 to 1. It never falls */
} MoaModsProgress;

/* Called often, on the thread of the caller. False stops the work. It must return, and may not leave by longjmp or an exception. */
typedef bool (*MoaModsProgressFn)(const MoaModsProgress *progress, void *context);

/* An image may be a cartridge in any of the three dump orders (.z64, .v64, .n64), a disc as a CHD, a plain image (.iso, .bin) or the sheet of
 * one (.cue), or a ZIP archive that holds one of them. The ending of a name decides nothing but for a sheet. */

/* Finds the images in the ROM folders whose pack is missing or out of date. A pack is out of date once this library would make another one.
 * It reads no image when every pack is up to date. progress may be NULL. */
MoaModsStatus moa_mods_scan(const MoaModsFolders *folders, MoaModsProgressFn progress, void *context, MoaModsScan *out);

/* Installs the pack of each row that waits. One that is refused does not stop the others, and the call then answers MOA_MODS_FAILED. */
MoaModsStatus moa_mods_install(const MoaModsFolders *folders, MoaModsScan *scan, MoaModsProgressFn progress, void *context);

/* Tells what a file is. Any edition of a game in any form of its file makes the same pack, so its id alone tells two of them as one. It fills
 * id, title, serial and path, also for an image that is refused, whose message then is a few words for a player. */
MoaModsStatus moa_mods_identify(const char *path, MoaModsRom *out);

#ifdef __cplusplus
}
#endif

#endif
