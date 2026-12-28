/* The second game, the cartridge NT2X revision 0: its arenas and the fighters of its matches. */
#ifndef GAMES_TUROK2_H
#define GAMES_TUROK2_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/level.h"
#include "core/skin.h"

extern const Layout TUROK2;
static const double TUROK2_METRES = 0.02; /* of a source unit */

/* A corner of the walked mesh that stands elsewhere in the arena than in the cartridge, by its number and a move in metres. */
typedef struct {
    int corner;
    Vec by;
} CornerMove;

/* One arena. Nothing else in this folder knows a level. */
typedef struct {
    const char *id, *title;
    size_t archive;
    const char *name; /* that the archive gives itself */
    const CornerMove *moves;
    size_t move_count;
} ArenaRow;
[[nodiscard]] const ArenaRow *arena_row(const char *id);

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

enum { ACTOR_DOOR = 6, ACTOR_PROP = 10, ACTOR_PLAYER = 11, OPEN_EDGE = 0xFFFF };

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
/* The picture that an actor shows of each texture, or RUNS_THROUGH. */
[[nodiscard]] int cart_variation(const Cart *cart, int actor);
/* The first variant of an object as it stands in the start of its first clip. An object may draw nothing. */
[[nodiscard]] const ObjectModel *cart_model(Cart *cart, int object);

/* The walked mesh in reach of the starts in metres, and its surfaces. Surface 0 is dry, the others one for each water height. */
[[nodiscard]] Triangles ground_walked(const Archive *archive, const Things *starts, Json **surfaces);
/* Adds the drawn walls. A face with holes in its picture lets a shot through and stays out. */
void ground_add_walls(Triangles *solid, const PlacedObjects *placed, const LevelPictures *pictures);
/* Whether the walked mesh goes on behind a door, seen from both of its sides. */
[[nodiscard]] bool ground_leads_on(const PlacedObject *door, const Triangles *floors);

void turok2_add_arena(Pack *pack, Cart *cart, const ArenaRow *row, Arenas *arenas);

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
