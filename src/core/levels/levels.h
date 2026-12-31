/* The export of every level archive of a cartridge as it is stored: each one becomes an arena of the pack or stands in the report
 * data/<pack>/levels.json with the reason of its refusal. A converter reads an archive into an ArchiveLevel, in metres, and this
 * folder writes it. It names no game. */
#ifndef CORE_LEVELS_H
#define CORE_LEVELS_H

#include "core/catalog.h"
#include "core/light_rig.h"
#include "core/warps.h"

/* What one archive holds. */
typedef struct {
    const char *name; /* that the archive gives itself, or NULL */
    Json *surfaces, *starts, *instances, *pickups;
    Json *nav; /* or NULL */
    Bytes model, collision;
    Bytes view;       /* the preview picture, or empty for a game whose levels get none */
    Json *sources;    /* of the model and the collision */
    Json *own;        /* of level.json and the view */
    LevelLight light; /* of the cartridge */
    const char *baked; /* how the cartridge stores light in the level: absent, light_volumes or vertex_colors */
    Texts notes;      /* what of the archive the level does not hold, for the report */
    double metres;    /* of a source unit in this level: the scale of its world and of its items */
    Json *mechanisms; /* mechanisms.json of the level, or NULL for one that holds none */
} ArchiveLevel;

typedef struct {
    size_t count; /* archives of the level bank */
    void *context;
    Json *source;  /* of the whole bank */
    double unit;  /* metres of a source unit at the true size of the game */
    double radius; /* of the collision of the player, in source units */
    size_t (*parts)(void *context, size_t archive); /* members of the archive */
    ArchiveLevel (*read)(void *context, size_t archive);
} LevelBank;

/* Adds an arena for each archive that reads and fits the game, and the report that names every other one. The arenas go behind
 * those that the list holds, so call it after the music of the list. */
void levels_export(Pack *pack, const LevelBank *bank, Arenas *arenas);

/* The bank of the levels of a layout, without its two functions. catalogs/normalization.json gives its scale. */
[[nodiscard]] LevelBank levels_bank(const Layout *layout, const Source *source, void *context);
/* The members of one archive of the level bank. */
[[nodiscard]] BytesList levels_parts(const Layout *layout, const Source *source, size_t archive);

/* How a place of the source world stands in the level: its size in metres, and whether its z turns over. */
typedef struct {
    double metres;
    bool turned;
} LevelFrame;

[[nodiscard]] Vec levels_place(const LevelFrame *frame, Vec at);

[[nodiscard]] Json *levels_start(int64_t source, Vec at, double yaw);
[[nodiscard]] Json *levels_instance(int object, int actor, Vec at, Vec scale);
[[nodiscard]] Json *levels_pickup(int object, int actor, Vec at, double radius);

/* A start for each warp into an archive whose key no pad leads to. pads holds those keys. */
[[nodiscard]] Json *levels_starts(const Warps *warps, size_t archive, const Ints *pads, const LevelFrame *frame);
/* Whether a warp with a key leads into an archive. */
[[nodiscard]] bool levels_leads_here(const Warps *warps, int key, size_t archive);

/* The number that stands most often in a list, the least of those that do. The list holds one at least. */
[[nodiscard]] int levels_most(const Ints *numbers);

#endif
