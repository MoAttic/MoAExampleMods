/* The level archives of the first game as the cartridge stores them: their rows, their scenery and its pictures.
 *
 * All of it holds for Turok 1 only: the six parts of an archive, tables in byte planes, every row layout, the 38.272 tile and 5.12
 * height step of compact rows and the quaternion bytes over 127. */
#ifndef GAMES_TUROK1_STORED_H
#define GAMES_TUROK1_STORED_H

#include "core/n64gfx.h"
#include "games/turok1/turok1.h"

enum { NO_NEIGHBOUR = 0xFFFF };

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

/* The picture that an actor of the actor table shows. */
[[nodiscard]] int turok1_variation(const BytesList *actors, int actor);
/* One level archive with the actors that its scenery names. */
[[nodiscard]] Level level_read(const Source *source, size_t archive);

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

/* The glTF file of placements: one mesh for each source object, one node for each placement, nodes grouped into clusters. objects
 * gets the numbers of the objects that it draws. */
[[nodiscard]] Bytes level_model(Library *library, const Placement *const *placements, size_t count, Ints *objects);

/* Every level archive as an arena of its own, with the report of those that are none. */
void turok1_export_levels(Pack *pack, Arenas *arenas);

#endif
