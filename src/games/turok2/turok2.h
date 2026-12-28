/* The second game, the cartridge NT2X revision 0: its arenas and the fighters of its matches. */
#ifndef GAMES_TUROK2_H
#define GAMES_TUROK2_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/level.h"
#include "core/n64music.h"
#include "core/skin.h"

extern const Layout TUROK2;
/* Metres of a source unit. Every start of the game names a body with the radius 40.96 and the step 30.72, which are those of a Rage Wars
 * fighter, and the levels of the matches and of the story hold one size. So a unit is that of Rage Wars. An arena with corridors too low
 * for that fighter is made larger by the size of its row. */
static const double TUROK2_METRES = 0.02;

/* A corner of the walked mesh that stands elsewhere in the arena than in the cartridge, by its number and a move in metres. */
typedef struct {
    int corner;
    Vec by;
} CornerMove;

/* A square of ground that shuts the space under a stair, over four corners of the walked mesh at the height of the first one. */
typedef struct {
    int corner[4];
} Cover;

/* A thing that an arena gets beside its archive, named by an instance: ladders from the edge of its floor down, or a raft over it. */
typedef struct {
    int instance;
    int flights; /* ladders one under the other, or 0 for a raft */
    int way;     /* 0 to 3: the edge lies along +x, +z, -x or -z of the level */
} Extra;

/* The sets of textures of the matches, in the order of the menu and of the pictures. The last two, paintball and Mr. Happy, are jokes that
 * no arena here shows. */
enum { SET_CASTLE, SET_STEEL_MILL, SET_OAK_FORT, SET_CATACOMBS, SET_JAILHOUSE, SET_BIG_CITY, SET_RED_DRAGON, SETS = 9 };

/* One arena. Nothing else in this folder knows a level. */
typedef struct {
    const char *id, *title;
    size_t archive;
    int scene;        /* the number of its starts in the warp table, or 0 for a story level, which starts at its own player */
    int set;          /* the picture that each texture with one for every set shows. A story level has no such texture */
    const char *name; /* that the archive gives itself */
    const CornerMove *moves;
    size_t move_count;
    const Extra *extras;
    size_t extra_count;
    const Cover *covers;
    size_t cover_count;
    double pit; /* metres that the floor of lava with no way out lies under the drawn lava, so that no bot takes it for a way down. A kill
                 * box of the seeds covers it. 0 for lava that one wades through */
    double size;      /* times the size of the cartridge, so 1 for a level that a fighter fits */
    const int *start; /* the number of the pickup where a story level starts instead of at its own player, or NULL */
} ArenaRow;
[[nodiscard]] const ArenaRow *arena_row(const char *id);
/* Metres of a source unit in an arena. */
[[nodiscard]] static inline double arena_metres(const ArenaRow *row)
{
    NEED(row->size > 0, "%s has no size", row->id);
    return TUROK2_METRES * row->size;
}
/* The songs of the cartridge and the gain of each. */
extern const Score TUROK2_SCORE;

typedef struct {
    int object, actor;
    Vec at, scale;
    Quat turn;
    int yaw;          /* of an instance: half turns over 32767 */
    double radius;    /* of a pickup */
    double bounds[6]; /* of scenery: the low and high corner around the position */
} Thing;

typedef struct {
    Thing *items;
    size_t count, room;
} Things;

typedef struct {
    Skin skin;
    double height, opacity; /* height is in source units over zero */
} CloudLayer;

typedef struct {
    int region, flags, corner[3], neighbour[3];
} Walked;

typedef struct {
    const char *name;
    Bytes light;
    BytesList regions;
    Vec *points;
    size_t point_count;
    Walked *triangles;
    size_t triangle_count;
    Things instances, scenery, pickups;
    struct {
        CloudLayer *items;
        size_t count, room;
    } clouds;
    Json *source;
} Archive;

[[nodiscard]] Archive turok2_archive(const Source *source, size_t number);

enum { ACTOR_PLATFORM = 2, ACTOR_DOOR = 6, ACTOR_PROP = 10, ACTOR_PLAYER = 11, OPEN_EDGE = 0xFFFF };
enum { WALKED_WET = 1, WALKED_WALL = 8, WALKED_LADDER = 16 }; /* flags of a walked triangle */
/* The surfaces that each arena has. One for each layer of water or lava follows. */
enum { SURFACE_GROUND, SURFACE_CLIMB, SURFACES };

/* A place where a fighter enters a scene. */
typedef struct {
    int row; /* its number in the warp table, or of the instance or the pickup in a story level */
    Vec at;
    double yaw; /* radians, as an instance turns */
} Start;

typedef struct {
    Start *items;
    size_t count, room;
    Json *source; /* of the table, or NULL for a story level */
} Starts;

/* The starts of a scene of the warp table. All of them must lie in one level. */
[[nodiscard]] Starts turok2_starts(const Source *source, int scene, size_t level);

/* How a platform moves, in source units and seconds. */
typedef struct {
    double rise, slide, angle; /* the slide goes along the sine and the cosine of the angle in x and z */
    double seconds, rest[2];   /* of one way, before it leaves and before it returns */
} Platform;

/* The banks that the levels of one pack share. Each object is read once. */
typedef struct {
    const Source *source;
    Spans objects;
    ObjectModel *models;
    BytesList actors;
    Json *actor_source;
    Ints grey; /* the numbers of the grey textures */
    LevelPictures pictures;
} Cart;

[[nodiscard]] Cart cart_open(Pack *pack);
/* The type of an actor. */
[[nodiscard]] uint32_t cart_actor(const Cart *cart, int actor);
[[nodiscard]] Platform cart_platform(const Cart *cart, int actor);
/* The picture that an actor shows of each texture, or RUNS_THROUGH. */
[[nodiscard]] int cart_variation(const Cart *cart, int actor);
/* The first variant of an object as it stands in the start of its first clip. An object may draw nothing. */
[[nodiscard]] const ObjectModel *cart_model(Cart *cart, int object);

/* The start of a story level at a pickup, on the ground under it. */
[[nodiscard]] Starts ground_pickup_start(const Archive *archive, int number);
/* The walked mesh in metres and its surfaces: all of it, or for a story level what is in reach of the starts. */
[[nodiscard]] Triangles ground_walked(const Archive *archive, const Starts *starts, double pit, double metres, Json **surfaces);
/* Adds the covers of an arena, which hold from above and from below. */
void ground_add_covers(Triangles *solid, const Archive *archive, const ArenaRow *row);
/* Adds the drawn walls and ceilings, and for a match the drawn floors that are no bed of water or lava. A face with holes in its picture
 * lets a shot through and stays out, and so do water and lava. The lava of a pit gives its floor instead. */
void ground_add_drawn(Triangles *solid, const PlacedObjects *placed, const LevelPictures *pictures, bool match, double pit);
/* The faces of an object where it stands. */
[[nodiscard]] Triangles lift_faces(const PlacedObject *placed);
/* Adds the extras of an arena, drawn and solid. */
void extras_add(Cart *cart, const ArenaRow *row, const Archive *archive, const Json *surfaces, PlacedObjects *placed, Triangles *solid);
/* Lowers the water of each room that it fills to the ceiling. */
void ground_sink(Triangles *solid, Json *surfaces);
/* The ladders that a bot can take, as ladder_rows of the core finds them, and those that lean too. */
[[nodiscard]] Json *ground_ladders(const Triangles *solid);
/* The rows of the platforms that stop beside a floor at both ends, and each as a node of its own among the placed objects. Any other one
 * stands still where it rests, drawn and solid. */
[[nodiscard]] Json *lifts_add(Pack *pack, Cart *cart, const char *base, const Archive *archive, double metres, PlacedObjects *placed,
                              Triangles *solid);
/* Whether the walked mesh goes on behind a door, seen from both of its sides. */
[[nodiscard]] bool ground_leads_on(const PlacedObject *door, const Triangles *floors);

void turok2_add_arena(Pack *pack, Cart *cart, const ArenaRow *row, Arenas *arenas);
/* An object where it stands, with the batches that can be drawn. */
[[nodiscard]] PlacedObject placed_of(Cart *cart, const Thing *thing, double metres);

/* One fighter of the select screen. */
typedef struct {
    const char *id, *title;
    const Masses *masses;
    const Preview *preview; /* NULL leaves the crop of the game as it is */
} FighterRow;

typedef struct {
    Fighter *items;
    size_t count, room;
} Fighters;

/* What the actor of a player names: a variant of the shared object, and the picture that it shows of each texture. */
typedef struct {
    size_t variant;
    int picture;
} PlayerLook;

/* The fighters in the order of the players. */
[[nodiscard]] const FighterRow *turok2_roster(size_t *count);
/* Reads the actor of a player. One of another number is refused. */
[[nodiscard]] PlayerLook turok2_player(Bytes actor, size_t player);
/* Gives the mesh of the ends of the feet, the head and the left hand to the joint above, so that every fighter carries its head, hands
 * and feet on the same joints. An end that bends in a clip is refused. */
void turok2_fold_ends(Figure *figure);
/* Turns the normals out that point against the faces around them. The cartridge holds those of five fighters inside out. */
void turok2_face_out(Figure *figure);
[[nodiscard]] Fighters turok2_characters(Pack *pack, const Cart *cart);

void turok2_weapons(Pack *pack, CueFinder find);
void turok2_lights(Pack *pack, const Overlay *overlay);

#endif
