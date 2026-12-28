/* The third game, the cartridge NTKP revision 0: its arena and the player character. */
#ifndef GAMES_TUROK3_H
#define GAMES_TUROK3_H

#include "core/catalog.h"
#include "core/level.h"
#include "core/skin.h"

extern const Layout TUROK3;
/* Metres of a source unit. The game holds two sizes of a fighter, in the fields 0xF8 of its actor records. The hero of the story, actor 0,
 * is 114.688 units tall, and the fighters of its own matches are 184.32, as those of Rage Wars are. This arena is a level of the story, so
 * it grows by the two heights. Each door that took the hero then takes a fighter. A unit of a match is 0.02 m. */
static const double TUROK3_METRES = 0.02 * 184.32 / 114.688;
/* The archives of the arena, joined in their shared frame. */
enum { ARCHIVE_COUNT = 2 };
extern const int TUROK3_ARCHIVES[ARCHIVE_COUNT];

typedef struct {
    int object, actor;
    Vec at, scale;
    Quat turn;        /* of scenery, of any length */
    int yaw;          /* of an instance: half turns over 32767 */
    double radius;    /* of a pickup */
    double bounds[6]; /* of scenery: the low and high corner around the position, cut to the upper half of each float */
} Thing;

typedef struct {
    Thing *items;
    size_t count, room;
} Things;

typedef struct {
    int from, to, kind;
} NavPointLink;

typedef struct {
    Things scenery, instances, pickups;
    Vec *points;
    NavPointLink *links;
    size_t point_count, link_count;
    BytesList regions; /* one record of fog for each */
    Json *source;
} Archive;

[[nodiscard]] Archive turok3_archive(const Source *source, int number);

enum { ACTOR_PLATFORM = 2, ACTOR_PLAYER = 11 };
/* The surfaces of the arena. */
enum { SURFACE_GROUND, SURFACE_CLIMB, SURFACES };

typedef struct {
    uint32_t type;
    bool hidden;       /* scenery that is solid and never drawn */
    double rise;       /* source units that a platform moves up, negative for down */
    double slide;
    double seconds;    /* of one move */
    double delays[2];  /* seconds before it goes and before it returns */
} Actor;

typedef struct {
    BytesList records;
    Json *source;
} Actors;

[[nodiscard]] Actors actors_read(const Source *source);
[[nodiscard]] Actor actor_at(const Actors *actors, int number);
/* The picture that an actor shows of each texture, or RUNS_THROUGH. */
[[nodiscard]] int actor_variation(const Actors *actors, int number);

/* The first variant of an object with its collision, in object units. Each triangle holds a surface of the arena. */
typedef struct {
    ObjectModel model;
    Triangles solid;
} SolidModel;
[[nodiscard]] SolidModel solid_model_read(const Source *source, int object);

/* The light block that the game hands to the chip for a level: the ambient colour twice, then the colour of one directional light twice
 * and its direction, each in four bytes. */
enum { WORLD_LIGHT_START = 0x00103F20, WORLD_LIGHT_END = 0x00103F38 };

void turok3_add_arena(Pack *pack, Arenas *arenas);
[[nodiscard]] Fighter turok3_character(Pack *pack);
void turok3_lights(Pack *pack, const Overlay *overlay);

#endif
