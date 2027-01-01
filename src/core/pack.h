/* A pack under construction: its files, where each came from, the overlays on top and the finished archive. */
#ifndef CORE_PACK_H
#define CORE_PACK_H

#include "core/image.h"

typedef struct {
    const char *path;
    Bytes data;
    Json *sources;
} PackFile;

typedef struct {
    const char *id, *converter, *version;
    const Source *source;
    PackFile *items;
    size_t count, room;
    Json *overlays;
    bool finished;
    size_t added; /* files so far, which a host shows */
} Pack;

[[nodiscard]] Pack pack_new(const char *id, const Source *source, const char *converter, const char *version);
/* The file at a path, or NULL. */
[[nodiscard]] PackFile *pack_find(const Pack *pack, const char *path);
/* The bytes of a file, which has to be there. */
[[nodiscard]] Bytes pack_bytes(const Pack *pack, const char *path);
[[nodiscard]] Json *pack_json(const Pack *pack, const char *path);
/* Adds one file. sources is a list of the rows of source_span_of, or of the overlay that it came from. */
void pack_add(Pack *pack, const char *path, Bytes data, Json *sources);
/* Adds one file that has one source row. */
void pack_add_from(Pack *pack, const char *path, Bytes data, Json *row);
/* Adds a file that another part of the pack may hold already with the same bytes. */
void pack_share(Pack *pack, const char *path, Bytes data, Json *sources);
/* Takes a file out and answers its sources, or an empty list when there is no such file. */
[[nodiscard]] Json *pack_take(Pack *pack, const char *path);

/* One line of an overlay.json with its bytes. */
typedef struct {
    const char *file, *to, *base;
    Bytes data;
    Json *row; /* its row in the sources of a file */
} Overlay;

/* Applies one overlay of a kind that changes converted files. */
typedef struct {
    const char *kind;
    const char *target; /* the file name that the overlay writes, or NULL for any */
    void (*apply)(Pack *pack, const Overlay *overlay);
} Handler;

/* The lines of overlay.json that this build lays. A build without maps leaves out each overlay of an arena. */
[[nodiscard]] Json *pack_overlays(const char *id);
/* Lays the overlays of a folder on the converted files. An overlay made for another base is refused. */
void pack_apply_overlays(Pack *pack, const Handler *handlers, size_t count);
/* A build without maps refuses a pack that holds anything of one: a level, its music or an arena of the listing. One without items
 * refuses a weapon and a pickup. */
void pack_check_scope(const Pack *pack);
/* True for a file that holds what the cartridge stores as it is stored: each picture, shape, sound and figure by its number. No game reads
 * it, and its numbers and its content are those of the one image. All other files are what a game reads. */
[[nodiscard]] bool pack_is_stored(const char *path);
/* Writes the manifest. It names no time, host, user or folder, so equal input gives an equal pack. canonical_sha256 is the digest of all that
 * a game reads, by which the packs of two editions are told to be the same. */
void pack_finish(Pack *pack);
/* The finished pack as a stored ZIP file, the one form that the game reads. */
[[nodiscard]] Bytes pack_archive(const Pack *pack);

/* What a pack is held to, see core/audit.h. */
typedef struct AuditRules AuditRules;

/* What a game offers for one pack id. */
typedef struct {
    const char *id, *version;
    const char *title; /* of its game, as the pack and the host show it */
    const char *ending; /* rompack for a pack made from a cartridge or disc of the player, modpak for original work */
    const Edition *editions; /* each image that it was proved on or that it refuses by name. The first is the reference */
    size_t edition_count;
    const char *const *carts; /* how the ids of its cartridges start, which every release of the game has, or NULL for a disc */
    size_t cart_count;
    const char *volume; /* what every release calls its disc, or NULL for a cartridge */
    /* Each retail release of a disc game. A disc that no edition lists is the release whose boot program it holds, which the serial names:
     * SLUS-20946 boots SLUS_209.46. It has to hold every file that is needed. */
    const Edition *releases;
    size_t release_count;
    const char *const *needs;
    size_t need_count;
    Source (*read)(const char *path);
    void (*convert)(Pack *pack);
    const char *(*character)(size_t index); /* the name of a character in menu order, or NULL past the last one */
    const Handler *handlers;
    size_t handler_count;
    const AuditRules *audit;
} Converter;

/* The edition that an image is, by its digest, or NULL. */
[[nodiscard]] const Edition *edition_find(const Converter *converter, const char *sha256);
/* The edition by what a scan knows an image by, or NULL. */
[[nodiscard]] const Edition *edition_known(const Converter *converter, const char *key);
/* The retail release whose boot program that is, or NULL. boot may be NULL. */
[[nodiscard]] const Edition *release_booted(const Converter *converter, const char *boot);

/* The digest of all that decides what a pack holds: the sources of the converters, the assets and the switches of the build. */
extern const char installer_build[];

/* The finished archive of one pack from the file of its source. A pack that fails the import audit is refused. */
[[nodiscard]] Bytes pack_build(const Converter *converter, const char *source_path);
/* The converted files alone, for the bakes of the author. No overlay lies on them, so no game takes this pack. */
[[nodiscard]] Bytes pack_ground(const Converter *converter, const char *source_path);
/* The measures of the import audit as a document. It refuses nothing, so a pack that fails can be read. */
[[nodiscard]] Json *pack_audit(const Converter *converter, const char *source_path);

#endif
