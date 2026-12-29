/* The one call into Recast and Detour, which are C++ libraries. */
#ifndef BAKE_RECAST_H
#define BAKE_RECAST_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The commit of Recast that every bake names. */
#define RECAST_COMMIT "6dc1667f580357e8a2154c28b7867bea7e8ad3a7"

/* An upright column that no fighter may stand in. Its outline is convex, seen from above. */
enum { COLUMN_CORNERS = 32 };
typedef struct {
    float outline[3 * COLUMN_CORNERS]; /* x, y, z of each corner */
    int count;
    float low, high; /* the heights between which its floor is shut */
} RecastColumn;

typedef struct {
    float cell, cell_height, height, climb, radius;
    const float *points; /* x, y, z of each */
    const int *triangles; /* three points of each */
    const unsigned char *areas; /* of each triangle: 0 none, 1 walk, 2 swim */
    int point_count, triangle_count;
    const float *link_ends; /* the start and the end of each, x, y, z */
    const unsigned char *link_kinds, *link_both; /* both is 1 for a link that goes both ways */
    int link_count;
    const RecastColumn *columns;
    int column_count;
} RecastInput;

/* Takes the bytes of a finished tile, which are gone after the call. */
typedef void (*TileTaker)(const unsigned char *tile, size_t size, void *context);

/* One solo bake to one Detour tile. Answers NULL, or the name of the step that failed. */
const char *recast_tile(const RecastInput *input, TileTaker take, void *context);

#ifdef __cplusplus
}
#endif

#endif
