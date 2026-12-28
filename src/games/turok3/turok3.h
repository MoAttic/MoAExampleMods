/* The third game, the cartridge NTKP revision 0: its arenas and the fighters of its matches. */
#ifndef GAMES_TUROK3_H
#define GAMES_TUROK3_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/level.h"
#include "core/skin.h"

extern const Layout TUROK3;
/* Metres of a source unit. The game holds two sizes of a fighter, in the fields 0xF8 of its actor records. The fighters of its own matches,
 * actors 10 to 26, are 184.32 units tall, as those of Rage Wars are, so a level of a match keeps 0.02 m a unit. The hero of the story,
 * actor 0, is 114.688, so a level of the story grows by the two heights. Each door that took the hero then takes a fighter. */
static const double MATCH_METRES = 0.02, STORY_METRES = 0.02 * 184.32 / 114.688;

enum { MOST_ARCHIVES = 2, MOST_LIQUIDS = 2 };
/* A box of the ground plan in level metres: its low and high x, then its low and high z. */
typedef struct {
    double x[2], z[2];
} Cut;
/* One data row for an arena. */
typedef struct {
    const char *id, *title;
    size_t archive_count;
    int archives[MOST_ARCHIVES]; /* joined in their shared frame */
    int liquids[MOST_LIQUIDS];   /* the objects that draw the faces of a liquid, which a fighter passes, and 0 ends them */
    const Cut *cut;              /* the part of the level that is the arena, or NULL for all of it */
} ArenaRow;
enum { ARENA_ROWS = 51 };
extern const ArenaRow TUROK3_ARENAS[ARENA_ROWS];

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

/* A piece of the ground plan under liquid, in source units. */
typedef struct {
    double x[3], z[3], top; /* top is the highest place of the liquid */
    size_t region;
    double damage; /* 0 for water */
} Pool;

typedef struct {
    Pool *items;
    size_t count, room;
} Pools;

typedef struct {
    Things scenery, instances, pickups;
    Vec *points;
    NavPointLink *links;
    size_t point_count, link_count;
    BytesList regions; /* one record of fog for each */
    Pools pools;
    bool match; /* a level of a match, not of the story */
    Json *source;
} Archive;

[[nodiscard]] Archive turok3_archive(const Source *source, int number);
[[nodiscard]] static inline double archive_metres(const Archive *archive) { return archive->match ? MATCH_METRES : STORY_METRES; }

enum { ACTOR_PLATFORM = 2, ACTOR_PLAYER = 11 };
/* The surfaces of an arena. Those of its liquids come after them. */
enum { SURFACE_GROUND, SURFACE_CLIMB, SURFACES };

/* Gives each floor that lies in a pool the surface of its liquid, and adds these to the surfaces of the level. The solid is in metres. A
 * liquid stands as high as its drawn face, or as its pool says when none is drawn there, and never over a roof. A floor under two heights
 * is cut where they meet. */
void liquid_mark(Triangles *solid, const Pools *pools, const Doubles *faces, double metres, Json *surfaces);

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
[[nodiscard]] SolidModel solid_model_read(const Source *source, int object, const Ints *grey);
/* The numbers of the grey pictures, which take the two tints of a batch. */
[[nodiscard]] Ints grey_pictures(const Source *source);

/* The light block that the game hands to the chip for a level: the ambient colour twice, then the colour of one directional light twice
 * and its direction, each in four bytes. */
enum { WORLD_LIGHT_START = 0x00103F20, WORLD_LIGHT_END = 0x00103F38 };

/* Lowers the top of each ramp of 45 degrees by 1 cm. A fighter stands on a face up to 45.6 degrees, and the bake of the bots on one of less
 * than 45, and the matches have many ramps right on that edge. */
void ease_ramps(Triangles *solid);
/* The foot and the head of each wall that a fighter climbs, for the bots. */
[[nodiscard]] Json *climb_rows(const Triangles *solid);

/* Whether the box from low to high reaches into a cut. */
[[nodiscard]] bool cut_reaches(const Cut *cut, Vec low, Vec high);
/* Cuts the solid at the sides of the box and closes each side with a wall. */
void cut_close(Triangles *solid, const Cut *cut);

void turok3_add_arenas(Pack *pack, Arenas *arenas);

/* A fighter of the matches, in the order of the table that the cartridge holds. */
typedef struct {
    const char *id, *title; /* the title is the name in the table */
    const struct Build *build;
    const Masses *masses;
    const Preview *preview;
} FighterRow;
enum { FIGHTER_COUNT = 17 };
extern const FighterRow TUROK3_FIGHTERS[FIGHTER_COUNT];

typedef struct {
    unsigned actor, model;
} FighterIds;
/* The ids that a row of the table names, for an image in big endian order. The row has to name the fighter of that place. */
[[nodiscard]] FighterIds turok3_fighter_ids(Bytes image, size_t row);
/* The number of the record of the fighter with an actor id. The two are not always the same. */
[[nodiscard]] int turok3_fighter_actor(const Actors *actors, unsigned id);
/* The body of its model that an actor wears. A fighter wears one for all four teams. */
[[nodiscard]] unsigned turok3_fighter_body(const Actors *actors, int number);
/* Adds the files of all fighters and answers their FIGHTER_COUNT entries. */
[[nodiscard]] Fighter *turok3_characters(Pack *pack);

void turok3_weapons(Pack *pack, CueFinder find);
void turok3_lights(Pack *pack, const Overlay *overlay);

#endif
