/* The collision file of a level: MTLM, version, vertex count and triangle count as four 32 bit little endian words, the vertices as
 * three 32 bit floats in metres, three 32 bit vertex numbers for each triangle, then its 16 bit surface number. */
#ifndef CORE_COLLISION_H
#define CORE_COLLISION_H

#include "core/n64gfx.h"

typedef struct {
    Vec corner[3];
    int surface;
} Triangle;

typedef struct {
    Triangle *items;
    size_t count, room;
} Triangles;

/* Triangles that share their vertices. */
typedef struct {
    const Vec *points;
    size_t point_count;
    const Face *faces;
    const int *surfaces; /* of each face */
    size_t face_count;
} Soup;

[[nodiscard]] Bytes collision_write(const Soup *soup);
/* The same for triangles that hold their own corners. Equal corners become one vertex. */
[[nodiscard]] Bytes collision_write_triangles(const Triangles *triangles);
[[nodiscard]] Soup collision_read(Bytes data);
[[nodiscard]] Triangles soup_triangles(const Soup *soup);

/* Its length is twice the area, and it points to the side that sees a, b, c turn counter clockwise. */
[[nodiscard]] Vec triangle_normal(const Vec corner[static 3]);
/* The height of a triangle at x and z. False where it does not reach, give or take slack as a part of its size. */
[[nodiscard]] bool triangle_over(const Vec corner[static 3], double x, double z, double slack, double *height);

#endif
