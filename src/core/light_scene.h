/* The drawn surface of a level as the light bake reads it: its triangles in metres and its materials. It names no game. */
#ifndef CORE_LIGHT_SCENE_H
#define CORE_LIGHT_SCENE_H

#include "core/files.h"
#include "core/pack.h"
#include "core/space.h"

/* albedo is the mean share of light that the surface gives back, for each colour, as linear light. */
typedef struct {
    const char *image; /* or NULL */
    Vec albedo;
    bool cutout, mirror; /* mirror repeats the picture mirrored along its first axis */
    Picture picture;     /* of a cutout */
} Material;

/* One triangle of one piece. paint is the colour of each corner, by which the light of the old game is multiplied. */
typedef struct {
    Vec corner[3], normal[3], paint[3];
    double uv[3][2];
    int material, piece;
    bool moving;
} SceneFace;

typedef struct {
    SceneFace *items;
    size_t count, room;
} SceneFaces;

/* A piece is one placed mesh. Its triangles stand together, in the order of its mesh. */
typedef struct {
    Material *materials;
    size_t material_count;
    SceneFaces faces;
} Scene;

/* The vector at length 1, or zero when it has none. */
[[nodiscard]] Vec unit_vec(Vec v);
/* A material that shows a picture. A pixel that is not solid makes it a cutout. */
[[nodiscard]] Material scene_painted(const char *image, Picture picture, bool mirror);
/* A material of one colour, given as stored values. */
[[nodiscard]] Material scene_plain(const double stored[static 3]);
/* The scene of a level.glb of the pack. The number of a piece is the number of its node. level is its level.json: only a node that its
 * lifts name moves, and each lift names one node. Any other part stands still and casts a shadow, with a name or without. */
[[nodiscard]] Scene scene_read(const Pack *pack, const char *geometry, const Json *level);

#endif
