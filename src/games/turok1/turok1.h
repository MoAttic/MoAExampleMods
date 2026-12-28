/* The first game, the cartridge NTUP revision 1: the arenas of Level 1, the four boss rooms and the fighters.
 *
 * All of it holds for Turok 1 only: the root offset, the slot numbers, the six parts of an archive, tables in byte planes, every row
 * layout, the 38.272 tile and 5.12 height step of compact rows and the quaternion bytes over 127. A later game has to measure its
 * own. */
#ifndef GAMES_TUROK1_H
#define GAMES_TUROK1_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/n64gfx.h"
#include "core/n64music.h"

extern const Layout TUROK1;
extern const Score TUROK1_SCORE;
/* Metres of a source unit. The player of this game, actor 549, has a collision radius of 20.48 units and is drawn 89 units tall (object
 * 482 at the scale 0.2). A fighter of Rage Wars has a radius of 40.96 units and stands 184.32, at 0.02 m a unit. So a level of this game
 * grows by the two radii, and each door that took its player then takes a fighter. */
static const double TUROK1_METRES = 0.04;
enum { NO_NEIGHBOUR = 0xFFFF };

/* The arenas of the pack. A warp table key that ends in 998 or 999 leads into a boss room. A boss room takes the number of the level
 * that holds its warp. */
typedef struct {
    const char *id, *title;
    int archive;
    bool pools; /* only the largest pool and the ground around it */
    int island; /* the pickup on the ground that the navmesh covers, as the seeds of the arena name it, or -1 for all of it */
} TurokArena;
enum { TUROK1_ARENA_COUNT = 6 };
extern const TurokArena TUROK1_ARENAS[TUROK1_ARENA_COUNT];

/* One scenery row in source units. A compact row has quarter turns, a static row a rotation. variation is the picture that its actor
 * shows of each texture, or RUNS_THROUGH. */
typedef struct {
    int object, variation;
    Vec at, scale;
    int turns; /* or -1 */
    Quat quat;
} Placement;

typedef struct {
    int object, actor;
    Vec at, scale;
    double radius; /* of a pickup */
} Thing;

typedef struct {
    int source; /* the key of the warp table */
    Vec at;
    double yaw;
} Warp;

typedef struct {
    int info, flags, corner[3], neighbour[3];
} Walked;

typedef struct {
    BytesList parts, infos;
    Vec *points;
    size_t point_count;
    Walked *triangles;
    size_t triangle_count;
    struct {
        Placement *items;
        size_t count, room;
    } placements;
    struct {
        Thing *items;
        size_t count, room;
    } instances, pickups;
    Json *source, *actor_source;
} Level;

/* A box seen from above. */
typedef struct {
    double low_x, low_z, high_x, high_z;
} Box;

/* The picture that an actor of the actor table shows. */
[[nodiscard]] int turok1_variation(const BytesList *actors, int actor);
/* One level archive with the actors that its scenery names. */
[[nodiscard]] Level level_read(const Source *source, size_t archive);
typedef struct {
    Warp *items;
    size_t count, room;
    Json *source;
} Warps;
/* The warps that lead into an archive, in source units. */
[[nodiscard]] Warps warps_read(const Source *source, size_t archive);

/* The triangle batches of one scenery object. */
typedef struct {
    int texture; /* or -1 */
    int flags;
    double scale[2]; /* texels for one unit of the stored coordinates, before the image size */
    N64Vertices vertices;
    Vec *normals;
    Faces faces;
    Tint tint;
} SceneBatch;

typedef struct {
    SceneBatch *items;
    size_t count;
    Json *source;
    bool read;
} SceneObject;

typedef struct {
    Skin skin;
    bool blended; /* its alpha mixes it with what stands behind it */
    Texture texture;
    const char **paths;
    bool cutout;
    Json *source;
} SceneTexture;

/* The objects and textures that the levels of one pack share. Each is read once. */
typedef struct {
    Pack *pack;
    Spans objects, pictures;
    SceneObject *read; /* by the number of the object */
    struct {
        SceneTexture *items;
        size_t count, room;
    } textures;
} Library;

[[nodiscard]] Library library_open(Pack *pack);
/* The finest detail level of a scenery object, which has one node. An object may draw nothing. */
[[nodiscard]] const SceneObject *library_object(Library *library, int number);
[[nodiscard]] const SceneTexture *library_texture(Library *library, const SceneBatch *batch);

/* Widens the upright slabs around the arena until each meets the next one of its row. */
void level_close_rows(Level *level, Library *library);

/* The glTF file of placements: one mesh for each source object, one node for each placement, nodes grouped into clusters. objects
 * gets the numbers of the objects that it draws. */
[[nodiscard]] Bytes level_model(Library *library, const Placement *const *placements, size_t count, Ints *objects);

/* The triangles of the swimming arena, one byte for each, with the box around them: the largest pool of island 0 and the island
 * around it. */
[[nodiscard]] uint8_t *level_pools(const Level *level, Box *box);
/* The collision file of the chosen triangles, or of all, and the surfaces they number. Surface 0 is dry, one follows for each water
 * height, and the last one is climbed. ladders gets the ladders that a bot takes over it, only those of the island under home when
 * there is a home in metres. */
[[nodiscard]] Bytes level_collision(const Level *level, const uint8_t *chosen, const Vec *home, Json **surfaces, Json **ladders);

/* Turok, the Campaigner, the Longhunter and the soldier, in the order of the menu. */
enum { TUROK1_FIGHTERS = 4 };
void turok1_fighters(Pack *pack, Fighter out[static TUROK1_FIGHTERS]);
/* What the reader knows of one fighter. */
typedef struct Role Role;
/* The batches of the nodes of an object with joints, and the parent of each node. The caller sets every parent to -1 first. A role
 * leaves out the batches that its fighter does not wear, and NULL keeps them all. */
[[nodiscard]] Batches turok1_nodes(const Role *role, const BytesList *nodes, int *parents, Ints *used);
/* The frames of one packed clip. */
[[nodiscard]] Poses turok1_clip(Bytes packed);
void turok1_weapons(Pack *pack, CueFinder find);
void turok1_lights(Pack *pack, const Overlay *overlay);

#endif
