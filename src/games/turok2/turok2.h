/* The second game, the cartridge NT2X revision 0: its arenas and the fighters of its matches. */
#ifndef GAMES_TUROK2_H
#define GAMES_TUROK2_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/figures/figures.h"
#include "core/later.h"
#include "core/level.h"
#include "core/light_rig.h"
#include "core/n64music.h"
#include "core/shapes/shapes.h"
#include "core/skin.h"
#include "core/swing.h"
#include "core/warps.h"
#include "core/weapon.h"

extern const Layout TUROK2;
/* How this game keeps the shapes of its objects. */
extern const ShapeReader TUROK2_SHAPES;
/* How this game keeps its figures. */
extern const FigureReader TUROK2_FIGURES;
/* The parent of each node, -1 for a root. */
[[nodiscard]] int *turok2_parents(const BytesList *nodes);
/* Metres of a source unit. Every start of the game names a body with the radius 40.96 and the step 30.72, which are those of a Rage Wars
 * fighter. So a unit is that of Rage Wars. An arena with corridors too low
 * for that fighter is made larger by the size of its row. */
static const double TUROK2_METRES = 0.02;

/* A flag of a vertex of an object: it keeps its stored colour and takes no light. */
enum { VERTEX_KEEPS_COLOUR = 0x80 };

/* The sets of textures of the matches, in the order of the menu and of the pictures. The last two, paintball and Mr. Happy, are jokes that
 * no arena here shows. */
enum { SET_CASTLE, SET_STEEL_MILL, SET_OAK_FORT, SET_CATACOMBS, SET_JAILHOUSE, SET_BIG_CITY, SET_RED_DRAGON, SETS = 9 };

/* One arena. Nothing else in this folder knows a level. */
typedef struct {
    const char *id, *title;
    size_t archive;
    int scene;        /* the number of its starts in the warp table */
    size_t set;       /* the picture that each texture with one for every set shows */
    const char *name; /* that the archive gives itself */
    const int *rafts; /* the instances that a raft lies over */
    size_t raft_count;
    double pit; /* metres that the floor of lava with no way out lies under the drawn lava, so that no bot takes it for a way down. A kill
                 * box of the seeds covers it. 0 for lava that one wades through */
    double size;      /* times the size of the cartridge, so 1 for a level that a fighter fits */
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

/* The shapes of a light volume. A ball falls off from its middle, a box shines one way and falls off to its nearest side, and a cone shines
 * along its first axis. */
enum { LIGHT_BALL, LIGHT_BOX, LIGHT_CONE, LIGHT_SHAPES };

/* A row of the light volumes of a cell, in source units. */
typedef struct {
    Bytes row;
    int shape;
    bool dark;           /* it takes its light away */
    bool flickers;       /* the game moves it around its stored colour */
    Vec at, size, turn;  /* its middle, half its sides, and radians about x, y and z. A box stands straight and turns its light alone */
    Vec colour;          /* 255 is full, and it may be more */
    double edge, flat;   /* the part of the way in from its rim over which it fades, and the share that reaches a face turned away */
} LightVolume;

typedef struct {
    LightVolume *items;
    size_t count, room;
} LightVolumes;

typedef struct {
    int object, actor;
    Vec at, scale;
    Quat turn;
    int yaw;          /* of an instance: half turns over 32767 */
    double radius;    /* of a pickup */
    double bounds[6]; /* of scenery: the low and high corner around the position */
    const LightVolumes *lights; /* of scenery: those of its cell, which alone light it. NULL takes those of the level */
    bool whole;       /* of an instance: it is lit as a whole and not corner by corner */
    double middle;    /* of an instance: how far above its place it is lit */
} Thing;

typedef struct {
    Thing *items;
    size_t count, room;
} Things;

typedef struct {
    int region, flags, corner[3], neighbour[3];
} Walked;

/* A cell of the grid, with its rectangle in source units. */
typedef struct {
    double low_x, low_z, high_x, high_z;
    const LightVolumes *lights;
} Cell;

typedef struct {
    Cell *items;
    size_t count, room;
} Cells;

typedef struct {
    const char *name;
    Bytes light;
    BytesList regions;
    Vec *points;
    size_t point_count;
    Walked *triangles;
    size_t triangle_count;
    Things instances, scenery, pickups;
    LightVolumes lights; /* of all cells, each once */
    LightVolumes flat;   /* those with a side of no length, each once. They hold no place and light nothing */
    Cells cells;         /* that hold tables, in the order of the grid */
    Json *source;
} Archive;

[[nodiscard]] Archive turok2_archive(const Source *source, size_t number);
/* Adds the tables of a cell. The cartridge names a light volume in each cell that it reaches. Answers those of this cell, in the order
 * of its table. */
[[nodiscard]] const LightVolumes *turok2_cell(Archive *out, Bytes cell);
/* The volumes that light an object as a whole at a place: the first ten of its cell whose boxes hold the place. The cell is the first
 * one of the grid whose rectangle holds it. */
[[nodiscard]] LightVolumes lights_at(const Archive *archive, Vec at);
/* The volumes that light the corners of an object in a box of low and high corner: the first 64 whose boxes reach into it. */
[[nodiscard]] LightVolumes lights_within(const LightVolumes *lights, const double box[static 6]);
/* Gives the vertices of the first block of an object the colours that its part 1 adds to their light: a set with one table of zero,
 * red, green and blue for each block, each color a signed byte of half its value. An empty part adds none. */
void turok2_own_colours(N64Vertices *block, Bytes part, size_t blocks);
/* How far above its place an instance is lit, by the record of its actor. */
[[nodiscard]] double actor_middle(Bytes record);
/* A row of 72 bytes of the fourth table of a cell. A flickering one has the colour that it rests on. */
[[nodiscard]] LightVolume turok2_light_volume(Bytes row);

enum { ACTOR_PLATFORM = 2, ACTOR_DOOR = 6, ACTOR_PROP = 10, ACTOR_PLAYER = 11, OPEN_EDGE = 0xFFFF };
enum { WALKED_WET = 1, WALKED_WALL = 8, WALKED_LADDER = 16 }; /* flags of a walked triangle */
/* The surface that each arena has. One for each layer of water or lava follows. */
enum { SURFACE_GROUND, SURFACES };

/* A place where a fighter enters a scene. */
typedef struct {
    int row; /* its number in the warp table */
    Vec at;
    double yaw; /* radians, as an instance turns */
} Start;

typedef struct {
    Start *items;
    size_t count, room;
} Starts;

/* The starts of a scene of the warp table. All of them must lie in one level. */
[[nodiscard]] Starts turok2_starts(const Warps *warps, int scene, size_t level);
/* The banks that the levels of one pack share. Each object is read once. */
typedef struct {
    const Source *source;
    Spans objects;
    ObjectModel *models;
    Batch *lit; /* of each object that was read: a corner for every vertex that takes light, in the order of the block */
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

/* The walked mesh in metres and its surfaces. */
[[nodiscard]] Triangles ground_walked(const Archive *archive, double pit, double metres, Json **surfaces);
/* Adds the drawn walls and ceilings, and the drawn floors that are no bed of water or lava. A face with holes in its picture lets a
 * shot through and stays out, and so do water and lava. The lava of a pit gives its floor instead. */
void ground_add_drawn(Triangles *solid, const PlacedObjects *placed, const LevelPictures *pictures, double pit);
/* The faces of an object where it stands. */
[[nodiscard]] Triangles object_faces(const PlacedObject *placed);
/* Adds the rafts of an arena, drawn and solid. */
void rafts_add(Cart *cart, const ArenaRow *row, const Archive *archive, const Json *surfaces, PlacedObjects *placed, Triangles *solid);
/* Lowers the water of each room that it fills to the ceiling. */
void ground_sink(Triangles *solid, Json *surfaces);
/* Adds the platforms where they rest, drawn and solid. */
void platforms_add(Cart *cart, const Archive *archive, double metres, PlacedObjects *placed, Triangles *solid);
/* Whether the walked mesh goes on behind a door, seen from both of its sides. */
[[nodiscard]] bool ground_leads_on(const PlacedObject *door, const Triangles *floors);

void turok2_add_arena(Pack *pack, Cart *cart, const ArenaRow *row, Arenas *arenas);
/* Every level archive as an arena of its own, with the report of those that are none. */
void turok2_export_levels(Pack *pack, Cart *cart, Arenas *arenas);
/* Refuses an archive whose scenery rows do not hold their meshes, for they are misread. */
void turok2_check_rows(const Archive *archive, Cart *cart, const char *id, double metres);
/* Everything that an arena draws, with its light. */
[[nodiscard]] PlacedObjects turok2_stand(const Archive *archive, Cart *cart, double metres, const Triangles *floors);
/* The light of the cartridge in one region of an archive. */
[[nodiscard]] LevelLight turok2_region_light(const Archive *archive, Bytes region, double metres);
/* An object where it stands, with the batches that can be drawn and the light of the cartridge on them. */
[[nodiscard]] PlacedObject placed_of(Cart *cart, const Archive *archive, const Thing *thing, double metres);

/* The catalog of the cartridge with a digest. Any other schema or cartridge is refused. */
[[nodiscard]] const Json *turok2_catalog(const char *sha256);
void turok2_catalog_check(const Json *catalog, const char *sha256);
/* Refuses an arena that the catalog does not name as one of a match, or that holds a path. */
void turok2_catalog_arena(const Json *catalog, size_t archive);

/* One fighter of the select screen. */
typedef struct {
    const char *id;
    const Masses *masses;
    Preview preview; /* its bay of character select */
    Framing face;    /* its portrait */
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

/* The body that a fighter wears from the story, the first variant of its object. The further ones are wounded. */
typedef struct {
    const char *fighter;
    int object;
    size_t joints;
    bool posed; /* its rest is no stance, so the start of its first clip counts */
    SwingRig rig;
} StoryLook;
enum { STORY_LOOKS = 6 };
extern const StoryLook TUROK2_STORY[STORY_LOOKS];

/* The fighters in the order of the players. */
[[nodiscard]] const FighterRow *turok2_roster(size_t *count);
/* The name of a fighter from the catalog, or NULL past the last one. */
[[nodiscard]] const char *turok2_character(size_t index);
/* Reads the actor of a player. One of another number is refused. */
[[nodiscard]] PlayerLook turok2_player(Bytes actor, size_t player);
/* Gives the mesh of the ends of the feet, the head and the left hand to the joint above, so that every fighter carries its head, hands
 * and feet on the same joints. An end that bends in a clip is refused. */
void turok2_fold_ends(Figure *figure);
/* Turns the normals out that point against the faces around them. The cartridge holds those of five fighters inside out. */
void turok2_face_out(Figure *figure);
[[nodiscard]] Fighters turok2_characters(Pack *pack, const Cart *cart);

/* A tuned row with the model and the time of a shot that the catalog gives its weapon. */
[[nodiscard]] WeaponRow turok2_weapon_row(const WeaponRow *tuned, const Json *facts);
void turok2_weapons(Pack *pack, CueFinder find);
void turok2_pickups(Pack *pack, CueFinder find);
void turok2_lights(Pack *pack, const Overlay *overlay);
/* The colour that the light volumes give a corner, 0 to 255 as the cartridge stores it. All in source units. */
[[nodiscard]] Vec lights_colour(const LightVolumes *lights, Vec at, Vec normal);
/* The light on an object as a whole. towards has the length 1, or 0 where no volume reaches it. */
typedef struct {
    Vec ambient, diffuse, towards;
} WholeLight;
[[nodiscard]] WholeLight lights_whole(const LightVolumes *lights, Vec at);
/* Gives each corner of an object the paint that makes the authentic rig show the colour of the light of the cartridge. The rig alone
 * lights the fighters. lit holds a corner for every vertex of the object that takes light. */
void lights_paint(PlacedObject *placed, const Archive *archive, const Thing *thing, const Batch *lit, double metres);

#endif
