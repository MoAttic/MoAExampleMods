/* What the levels of the later Turok games share: placed meshes as one glTF file.
 *
 * A level is in metres, y up and right handed. The source world is left handed, so its z turns over. An object is z up, and the game
 * places it with its y and z swapped. The two mirrors together are a turn, so the winding of a face stays. The games mark a batch
 * whose faces show from both sides, and the renderer hides the back of every other face, so the mark goes into the material. */
#ifndef CORE_LEVEL_H
#define CORE_LEVEL_H

#include "core/collision.h"
#include "core/pack.h"

/* Three rows of four: object units to metres. */
typedef struct {
    double v[3][4];
} Matrix;

/* The model of an object, posed: places and normals are in object units, z up. */
typedef struct {
    Batches batches;
    Json *source;
} ObjectModel;

[[nodiscard]] Vec matrix_apply(const Matrix *matrix, Vec point);
/* A place of the source world in the level. unit is the size of a source unit in metres. */
[[nodiscard]] Vec level_metres(Vec at, double unit);
[[nodiscard]] Json *rounded_vec(Vec at);
/* The turn of an instance about +y in the source world. It stores half turns over 32767. */
[[nodiscard]] Quat yaw_quat(int yaw);
/* The yaw of an instance in the level: about +y, 0 faces +z. */
[[nodiscard]] double level_heading(int yaw);
/* The matrix of an object from its row. */
[[nodiscard]] Matrix level_placement(Vec at, Vec scale, Quat turn, double unit);
/* Whether a placed mesh fills the bounds that its row stores around its position, in source units: the low corner, then the high
 * one. This proves the row and the placement. Each side may differ by slack and one part in 100, since the rows cut their
 * numbers. */
[[nodiscard]] bool level_fits(const Matrix *matrix, const double bounds[static 6], double slack, const Batches *batches, double unit);
/* The batches with each vertex moved from the space of its node to the space of the object. */
void level_pose(Batches *batches, const Place *pose, size_t joints);

typedef struct {
    Skin skin;
    const char **paths;
    size_t count, width, height;
    unsigned ticks;
    bool cutout, drawn;
    bool blend; /* the picture of a blended batch, with its own clearness */
} LevelPicture;

/* The textures that the levels of a pack share. Each is written once. */
typedef struct {
    Pack *pack;
    Spans bank;
    int64_t slot;
    /* A texture with this many pictures holds one for each set of the cartridge, and only that of the chosen set is read. 0 for none. */
    size_t sets, set;
    bool blends; /* the models of these pictures blend, as those of weapons and pickups do and those of levels do not */
    struct {
        LevelPicture *items;
        size_t count, room;
    } list;
} LevelPictures;

/* Whether a batch can be drawn, with its texture in the pack. A level has no blending. There a blended picture that fades out is a glow
 * or a stain and is left out, and any other one, such as water, is drawn solid. Where models blend, every batch is drawn. */
[[nodiscard]] bool level_picture_add(LevelPictures *pictures, const Batch *batch);
[[nodiscard]] const LevelPicture *level_picture(const LevelPictures *pictures, const Batch *batch);

typedef struct {
    int object, variation; /* the picture that it shows of each texture, or RUNS_THROUGH */
    Matrix matrix;
    Batches batches;
    const char *node; /* the name of a node that the game moves, which joins no cluster, or NULL */
} PlacedObject;

typedef struct {
    PlacedObject *items;
    size_t count, room;
} PlacedObjects;

/* Why a platform leaves its place of rest and its other stop, as the word of its actor says: "timed" or "ridden", then "timed" or
 * "empty". A word with any other bit is refused. */
[[nodiscard]] Json *lift_leaves(uint32_t word);

/* The normal of each corner as the file holds it, three numbers of length 1. A vertex that stores none takes the normal of its first face
 * with an area. A vertex whose faces all have no area draws nothing, so no light ever reads its normal, and it gets the up axis of its
 * object. */
[[nodiscard]] Doubles level_normals(const Batch *batch);
/* One mesh for each source object, and one for each placement whose corners have paint, which stands in COLOR_0. The meshes of one object
 * share all but the paint. One node for each placement, still nodes under clusters. A material lists its pictures and the time
 * of each, and a node says which one it shows. */
[[nodiscard]] Bytes level_glb(const PlacedObjects *placed, const LevelPictures *pictures);

#endif
