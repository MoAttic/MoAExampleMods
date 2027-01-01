/* What a cartridge holds and what a pack shows.
 *
 * catalog_add writes pack.json, the one file that both sides of the contract share. It names every fighter, every
 * arena and every weapon in menu order. */
#ifndef CORE_CATALOG_H
#define CORE_CATALOG_H

#include "core/pack.h"
#include "core/sets.h"

typedef struct {
    const char *name;
    size_t slot;
} Slot;

/* One data row for a cartridge. Its banks are the slots of one root set, so a bank is a slot number. */
typedef struct {
    const char *pack, *sha256;
    size_t root; /* offset of the root set */
    Slot slots[8];
    bool planes; /* the vertex rows lie in one plane for each byte */
    size_t colour_word, flag_word; /* words of a batch header */
} Layout;

/* The number of the slot of a bank. */
[[nodiscard]] size_t layout_slot(const Layout *layout, const char *name);
/* The byte range of a bank. */
[[nodiscard]] Span layout_span(const Layout *layout, const Source *source, const char *name);
/* The byte ranges of the members of a bank that is not packed as a whole. */
[[nodiscard]] Spans layout_bank(const Layout *layout, const Source *source, const char *name);

/* The parts of an object, whose number is that of the reference image, with the rounding of that one. */
[[nodiscard]] BytesList object_parts(const Source *source, Span span, int reference);

/* How the bay of character select shows a fighter, beside the crop that the game takes itself. */
typedef struct {
    double yaw;       /* degrees, more turns the face to the right of the picture */
    double zoom;      /* 1 for the crop of the game, more comes closer. The top of the figure stays where it is */
    double right, up; /* a move in shares of the width and of the height of the bay */
} Preview;

/* A character entry of pack.json. The game holds the first move for each one that the fighter lacks. */
typedef struct {
    const char *id, *title, *model, *portrait;
    Texts moves; /* in the order of its clips.json */
    const Preview *preview; /* NULL leaves the crop of the game as it is */
    const char *preview_model; /* a second model on the same rig that the menus show, or NULL */
    const char *preview_clips; /* a clips document for it, or NULL. It needs a preview_model */
} Fighter;

/* One music track of an arena. It plays on the instruments of its pack, data/<pack>/music.bin. */
typedef struct {
    const char *path;
    double gain; /* 0 to 1 */
    int fade_ms; /* how long it fades out when another one follows */
} Track;

typedef struct {
    Track *items;
    size_t count, room;
} Tracks;

typedef struct {
    const char *id, *title, *level;
    const char *portrait; /* its preview picture, or NULL */
    Tracks music; /* a match plays one of them, picked at random. An empty list leaves the music to the game */
} Arena;

typedef struct {
    Arena *items;
    size_t count, room;
} Arenas;

/* A weapon entry of pack.json. path is its weapon.json, pool its ammo_pool and alt_pool that of a second ammunition or NULL. */
typedef struct {
    const char *id, *title, *path, *pool, *alt_pool;
} WeaponEntry;

typedef struct {
    WeaponEntry *items;
    size_t count, room;
} WeaponEntries;

void catalog_add(Pack *pack, const char *kind, const char *title, const Fighter *fighters, size_t count, const Arenas *arenas);
/* Puts the weapons, in menu order, and the ammunition pools that they name into the listing that catalog_add wrote. */
void catalog_add_weapons(Pack *pack, const WeaponEntries *weapons);
/* Writes the names of clips.json into the entry of a fighter, for an overlay that adds clips after the listing. */
void catalog_refresh_moves(Pack *pack, const char *fighter);
/* Adds the mode flag to the arena of a level.json, for an overlay that places its flag and bases after the listing. */
void catalog_offer_flag(Pack *pack, const char *level);
/* The rules of pack.json and of the gib sheets that no schema can say. Call it on a pack whose overlays are applied. */
void catalog_check(const Pack *pack);

#endif
