/* Vectors, rotations and poses. */
#ifndef CORE_SPACE_H
#define CORE_SPACE_H

#include "core/common.h"

typedef struct {
    double v[3];
} Vec;

typedef struct {
    double v[4]; /* x, y, z, w */
} Quat;

/* Position and rotation of a joint in the space of its parent, or of the model. */
typedef struct {
    Vec at;
    Quat turn;
} Place;

/* The frames of a clip, each with one place for each joint. */
typedef struct {
    Place **items;
    size_t count, room;
} Poses;

[[nodiscard]] static inline Vec vec_add(Vec a, Vec b) { return (Vec){{a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2]}}; }
[[nodiscard]] static inline Vec vec_minus(Vec a, Vec b) { return (Vec){{a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2]}}; }
[[nodiscard]] static inline Vec vec_scaled(Vec a, double by) { return (Vec){{a.v[0] * by, a.v[1] * by, a.v[2] * by}}; }
[[nodiscard]] static inline double vec_dot(Vec a, Vec b) { return a.v[0] * b.v[0] + a.v[1] * b.v[1] + a.v[2] * b.v[2]; }
[[nodiscard]] static inline Vec vec_cross(Vec a, Vec b)
{
    return (Vec){{a.v[1] * b.v[2] - a.v[2] * b.v[1], a.v[2] * b.v[0] - a.v[0] * b.v[2], a.v[0] * b.v[1] - a.v[1] * b.v[0]}};
}
[[nodiscard]] double vec_length(Vec a);
[[nodiscard]] double vec_apart(Vec a, Vec b);
[[nodiscard]] Vec quat_rotate(Quat q, Vec v);
[[nodiscard]] Quat quat_multiply(Quat a, Quat b);
[[nodiscard]] Quat quat_inverse(Quat q);
/* The rotation at length 1. One without a length is refused. */
[[nodiscard]] Quat quat_unit(Quat q);
/* The places of the joints in the space of the model. A parent has a lower number than its joint, and a root has -1. */
[[nodiscard]] Place *world_of(const int *parents, const Place *pose, size_t count);

/* The rows of the turn of a rotation of any length. */
void quat_rows(Quat q, double out[static 3][3]);

static const Quat NO_TURN = {{0, 0, 0, 1}};

#endif
