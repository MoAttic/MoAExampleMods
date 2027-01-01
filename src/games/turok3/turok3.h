/* The third game, the cartridge NTKP revision 0: its arenas and the fighters of its matches. */
#ifndef GAMES_TUROK3_H
#define GAMES_TUROK3_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/figures/figures.h"
#include "core/later.h"
#include "core/level.h"
#include "core/light_rig.h"
#include "core/shapes/shapes.h"
#include "core/skin.h"
#include "core/swing.h"

extern const Layout TUROK3;
/* How this game keeps the shapes of its objects. */
extern const ShapeReader TUROK3_SHAPES;
/* How this game keeps its figures. */
extern const FigureReader TUROK3_FIGURES;
/* The parent of each node of a plain node block, -1 for a root. */
[[nodiscard]] int *turok3_parents(Bytes nodes, size_t *count);
/* Metres of a source unit. The fighters of the matches, actors 10 to 26, are 184.32 units tall, as those of Rage Wars are, so a level of
 * a match keeps 0.02 m a unit. */
static const double TUROK3_METRES = 0.02;

/* One data row for an arena. */
typedef struct {
    const char *id, *title;
    int archive;
    int liquid; /* the object that draws the faces of a liquid, which a fighter passes, or 0 */
} ArenaRow;
enum { ARENA_ROWS = 25 };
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
    Json *source;
} Archive;

[[nodiscard]] Archive turok3_archive(const Source *source, int number);

/* The story shows its heroes smaller against its world than a match does: the record of the first one, actor 0, states 114.688 units of
 * height where a fighter of a match stands 184.32. So a level of the story takes a larger unit, in which that hero stands as high as a
 * fighter does. An archive that is no arena of the matches is one of the story. */
[[nodiscard]] double turok3_level_metres(const BytesList *actors, int archive);

enum { ACTOR_PLATFORM = 2, ACTOR_PLAYER = 11 };
/* The surface of an arena. Those of its liquids come after it. */
enum { SURFACE_GROUND, SURFACES };

/* Gives each floor that lies in a pool the surface of its liquid, and adds these to the surfaces of the level. The solid is in metres. A
 * liquid stands as high as its drawn face, or as its pool says when none is drawn there, and never over a roof. A floor under two heights
 * is cut where they meet. */
void liquid_mark(Triangles *solid, const Pools *pools, const Doubles *faces, double metres, Json *surfaces);

typedef struct {
    uint32_t type;
    bool hidden;       /* scenery that is solid and never drawn */
    double rise;       /* source units that a platform moves up, negative for down */
    double slide;      /* source units that it moves along its heading */
    double heading;    /* radians of the slide, as the record holds it against the yaw of the instance */
    double move_s, go_delay_s, return_delay_s; /* the time of one way and the two waits of a platform */
    uint32_t platform_flags;
} Actor;

typedef struct {
    BytesList records;
    Json *source;
} Actors;

[[nodiscard]] Actors actors_read(const Source *source);
[[nodiscard]] Actor actor_at(const Actors *actors, int number);
/* mechanisms.json of a level: each placed platform that rises or slides, with its way in the values of the MoA struct Path, or NULL when
 * a level places none. instance is the place in the instances of the level, and metres the unit of the level. */
[[nodiscard]] Json *turok3_mechanisms(const Actors *actors, const Things *instances, double metres);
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
enum { WORLD_LIGHT = 0x00103F20, WORLD_LIGHT_SIZE = 0x18 };
/* The table of the fighters of a match in the program. */
enum { TUROK3_PLAYERS = 0x100150 };

/* Lowers the top of each ramp of 45 degrees by 1 cm. A fighter stands on a face up to 45.6 degrees, and the bake of the bots on one of less
 * than 45, and the matches have many ramps right on that edge. */
void ease_ramps(Triangles *solid);

/* How many placed objects of a level hold vertex colours, by part 14 of its archive: one member for each placed object. */
[[nodiscard]] size_t turok3_coloured(const BytesList *parts, size_t placed);

void turok3_add_arenas(Pack *pack, Arenas *arenas);
/* Every level archive as an arena of its own, with the report of those that are none. */
void turok3_export_levels(Pack *pack, Arenas *arenas);
/* The light of the cartridge in one region of an archive. */
[[nodiscard]] LevelLight turok3_region_light(const Source *source, const Archive *archive, Bytes region, double metres);

/* A fighter of the matches, in the order of the table that the cartridge holds. */
typedef struct {
    const char *id, *title; /* the title is the name in the table */
    const struct Build *build;
    const Masses *masses;
    Preview preview; /* its bay of character select */
    Framing face;    /* its portrait */
} FighterRow;
enum { FIGHTER_COUNT = 17 };
extern const FighterRow TUROK3_FIGHTERS[FIGHTER_COUNT];
/* The name of a fighter, or NULL past the last one. */
[[nodiscard]] const char *turok3_character(size_t index);

typedef struct {
    unsigned actor, model;
} FighterIds;
/* The ids that a row of the table names, for an image in big endian order. The row has to name the fighter of that place. */
[[nodiscard]] FighterIds turok3_fighter_ids(const Source *source, size_t row);
/* The number of the record of the fighter with an actor id. The two are not always the same. */
[[nodiscard]] int turok3_fighter_actor(const Actors *actors, unsigned id);
/* The body of its model that an actor wears. A fighter wears one for all four teams. */
[[nodiscard]] unsigned turok3_fighter_body(const Actors *actors, int number);
/* A joint of a scene that a joint of a fighter stands for. */
typedef struct {
    int joint;
    const char *name;
} SceneJoint;

/* The joints of a hero in the scenes of the story. Those that core leaves out fold onto the nearest one above them. */
enum { SCENE_CORE = 16, SCENE_FINGERS = 3 };
typedef struct {
    SceneJoint core[SCENE_CORE];
    int fingers[2][SCENE_FINGERS]; /* the first links of the right and of the left hand, the thumb last */
} SceneRig;

/* A body that a fighter wears from a scene of the story. */
typedef struct {
    const char *fighter, *id, *title; /* the id and the title of the look where the fighter wears another body first */
    int object;
    size_t joints;
    const SceneRig *rig;
} SceneLook;
enum { SCENE_LOOKS = 7 };
extern const SceneLook TUROK3_SCENES[SCENE_LOOKS];
/* The faces of a scene on the joints of a fighter, whose places as he stands straight are stands. rest is any pose of the scene, of which the
 * ways between its joints count. */
[[nodiscard]] Batches scene_onto(const SceneRig *rig, const Batches *scene, const int *parents, const Place *rest, size_t joints,
                                 const char *const *names, const Place *stands, size_t count);

/* The body that a fighter wears from the enemies of the story, the first one of its object. */
typedef struct {
    const char *fighter;
    int object;
    size_t joints;
    SwingRig rig;
} EnemyLook;
enum { ENEMY_LOOKS = 10 };
extern const EnemyLook TUROK3_ENEMIES[ENEMY_LOOKS];

/* Adds the files of all fighters and answers their FIGHTER_COUNT entries. */
[[nodiscard]] Fighter *turok3_characters(Pack *pack);

void turok3_weapons(Pack *pack, CueFinder find);
void turok3_pickups(Pack *pack, CueFinder find);
/* Whether an item turns on its place in the story or in a match. */
[[nodiscard]] bool turok3_turns(int number, bool match);
void turok3_lights(Pack *pack, const Overlay *overlay);

#endif
