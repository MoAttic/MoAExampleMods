/* The first game, the cartridge NTUP revision 1: the arenas of Level 1, the four boss rooms and the fighters.
 *
 * All of it holds for Turok 1 only: the root offset, the slot numbers, the six parts of an archive, tables in byte planes, every row
 * layout, the 38.272 tile and 5.12 height step of compact rows and the quaternion bytes over 127. A later game has to measure its
 * own. */
#ifndef GAMES_TUROK1_H
#define GAMES_TUROK1_H

#include "core/catalog.h"
#include "core/collision.h"
#include "core/cues.h"
#include "core/n64gfx.h"
#include "core/n64music.h"

extern const Layout TUROK1;
extern const Score TUROK1_SCORE;
/* Metres of a source unit. The player of this game, actor 549, has a collision radius of 20.48 units and is drawn 89 units tall (object
 * 482 at the scale 0.2). A fighter of Rage Wars has a radius of 40.96 units and stands 184.32, at 0.02 m a unit. So a level of this game
 * grows by the two radii, and each door that took its player then takes a fighter. */
static const double TUROK1_METRES = 0.04;

/* A box seen from above, in source units. One with no width is no box. */
typedef struct {
    double x0, z0, x1, z1;
} Box;

/* The arenas of the pack. A warp table key that ends in 998 or 999 leads into a boss room. A boss room takes the number of the level
 * that holds its warp. The rows stand in arenas/, one file for each level of the game. */
typedef struct {
    const char *id, *title;
    int archive;
    Box cut;    /* the part of the archive that the arena keeps, or no box for all of it */
    int island; /* the pickup of the archive on the ground that the navmesh covers, or -1 for all of it */
} TurokArena;
extern const TurokArena TUROK1_ARENAS[];
extern const size_t TUROK1_ARENA_COUNT;

/* Scenery has one node and stands as it is stored. A machine has a skeleton, and it rests at the end of its first clip. A door is open
 * at the end of its second one. */
typedef enum { POSE_STILL, POSE_REST, POSE_OPEN, POSES } Pose;

typedef struct SceneObject SceneObject;

/* One drawn row in source units. A compact row has quarter turns, any other one a rotation. variation is the picture that its actor
 * shows of each texture, or RUNS_THROUGH. */
typedef struct {
    int object, variation;
    Pose pose;
    Vec at, scale;
    int turns; /* or -1 */
    Quat quat;
    const SceneObject *made; /* what stands here in place of an object of the cartridge, or NULL */
    const char *node;        /* the name of a node that the game moves, which joins no cluster, or NULL */
} Placement;

typedef struct {
    Placement *items;
    size_t count, room;
} Placements;

typedef struct {
    int object, actor, type, yaw; /* only an instance has a type and a yaw, in half turns over 32767 */
    Vec at, scale;
    double radius; /* of a pickup */
} Thing;

typedef struct {
    int source; /* the key of the warp table */
    Vec at;
    double yaw;
} Warp;

typedef struct {
    int info, flags, corner[3];
} Walked;

typedef struct {
    BytesList parts, infos, actors;
    Vec *points;
    size_t point_count;
    Walked *triangles;
    size_t triangle_count;
    Placements placements;
    struct {
        Thing *items;
        size_t count, room;
    } instances, pickups;
    Json *source, *actor_source;
} Level;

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
    Vec *points, *normals; /* of the vertices, as the object stands in its pose */
    Faces faces;
    Tint tint;
} SceneBatch;

struct SceneObject {
    int number;
    Pose pose;
    SceneBatch *items;
    size_t count;
    bool read;
};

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
    SceneObject *read; /* by the number of the object times POSES plus its pose */
    struct {
        SceneTexture *items;
        size_t count, room;
    } textures;
} Library;

[[nodiscard]] Library library_open(Pack *pack);
/* The finest detail level of an object in a pose, y up. An object may draw nothing. */
[[nodiscard]] const SceneObject *library_object(Library *library, int number, Pose pose);
[[nodiscard]] Json *library_source(const Library *library, int number);
/* Whether a door has a clip that opens it. */
[[nodiscard]] bool library_opens(const Library *library, int number);
[[nodiscard]] const SceneTexture *library_texture(Library *library, const SceneBatch *batch);

/* Widens the upright slabs around the arena until each meets the next one of its row. */
void level_close_rows(Level *level, Library *library);

/* The glTF file of placements: one mesh for each pose of a source object, one node for each placement, nodes grouped into clusters. objects
 * gets the numbers of the objects that it draws. */
[[nodiscard]] Bytes level_model(Library *library, const Placements *placements, Ints *objects);
/* Adds the triangles of a placement in metres, on surface 0. */
void placement_faces(Library *library, const Placement *place, Triangles *out);

[[nodiscard]] static inline bool is_box(const Box *box) { return box->x1 > box->x0 && box->z1 > box->z0; }
/* Whether a place lies in a box. No box holds every place. */
[[nodiscard]] static inline bool box_holds(const Box *box, Vec at)
{
    return !is_box(box) || (box->x0 <= at.v[0] && at.v[0] <= box->x1 && box->z0 <= at.v[2] && at.v[2] <= box->z1);
}
/* A level with only the ground in a box, clipped at its sides. All else stays that of the level. */
[[nodiscard]] Level level_cut(const Level *level, const Box *box);
/* The scenery that reaches into a box. */
[[nodiscard]] Placements level_scenery(Library *library, const Level *level, const Box *box);
/* Closes each side of a box that the archive goes on beyond: a wall with the picture that most upright scenery shows, which goes on the
 * list of what is drawn. Gives its triangles in metres. cut is the level inside of the box. */
[[nodiscard]] Triangles level_close(Library *library, const Level *whole, const Level *cut, const Box *box, Placements *drawn);

/* What the machines of an arena add to it. */
typedef struct {
    Pack *pack;
    Library *library;
    const char *base; /* the folder of the arena */
    Placements *drawn;
    Triangles *solid; /* those that stand on the ground and close it */
    const Vec *home;  /* a place in metres on the ground that the navmesh covers, or NULL for all of it. A lift has both stops there */
    Json *lifts;      /* the rows of level.json */
} Machines;
/* Stands the doors, slabs, movers, portals and gates in a box. The ground under a lift leaves the level, since the lift takes it along. */
void level_machines(Machines *machines, Level *level, const Box *box);

/* What level.json says about the ground. */
typedef struct {
    Json *surfaces, *ladders;
    Json *pits; /* a place on each piece of ground that kills */
} Ground;
/* The collision file of the ground with other solid triangles, and the surfaces they number. Surface 0 is dry, one follows for each layer
 * of water or of a floor that hurts, and the last one is climbed. The ladders are those that a bot takes, only on the island under home
 * when there is a home in metres. */
[[nodiscard]] Bytes level_collision(const Level *level, const Triangles *solid, const Vec *home, Ground *ground);

/* Turok, the Campaigner, the Longhunter and the soldier, in the order of the menu. */
enum { TUROK1_FIGHTERS = 4 };
void turok1_fighters(Pack *pack, Fighter out[static TUROK1_FIGHTERS]);
/* What the reader knows of one fighter. */
typedef struct Role Role;
/* The batches of the nodes of an object with joints, and the parent of each node. The caller sets every parent to -1 first. A role
 * leaves out the batches that its fighter does not wear, and NULL keeps them all. */
[[nodiscard]] Batches turok1_nodes(const Role *role, const BytesList *nodes, int *parents, Ints *used);
/* The frames of one packed clip, with a place for each node that has one at rest. A later node is an anchor of an effect. */
[[nodiscard]] Poses turok1_clip(Bytes packed);
void turok1_weapons(Pack *pack, CueFinder find);
void turok1_lights(Pack *pack, const Overlay *overlay);
/* Refuses seeds that name no kill box for a piece of killing ground of level.json within the bounds of the navmesh, or more kill boxes
 * than the game holds. */
void turok1_check_kill(const Json *level, const Json *seeds, const Json *bounds, const char *file);

#endif
