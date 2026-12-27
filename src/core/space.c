#include "core/space.h"

#include <math.h>

#include "core/number.h"

Vec vec_add(Vec a, Vec b) { return (Vec){{a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2]}}; }
Vec vec_minus(Vec a, Vec b) { return (Vec){{a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2]}}; }
Vec vec_scaled(Vec a, double by) { return (Vec){{a.v[0] * by, a.v[1] * by, a.v[2] * by}}; }
double vec_dot(Vec a, Vec b) { return a.v[0] * b.v[0] + a.v[1] * b.v[1] + a.v[2] * b.v[2]; }
double vec_length(Vec a) { return length_of(a.v, 3); }
double vec_apart(Vec a, Vec b) { return vec_length(vec_minus(a, b)); }

Vec vec_cross(Vec a, Vec b)
{
    return (Vec){{a.v[1] * b.v[2] - a.v[2] * b.v[1], a.v[2] * b.v[0] - a.v[0] * b.v[2], a.v[0] * b.v[1] - a.v[1] * b.v[0]}};
}

Vec quat_rotate(Quat q, Vec v)
{
    double x = q.v[0], y = q.v[1], z = q.v[2], w = q.v[3];
    double tx = 2 * (y * v.v[2] - z * v.v[1]), ty = 2 * (z * v.v[0] - x * v.v[2]), tz = 2 * (x * v.v[1] - y * v.v[0]);
    return (Vec){{v.v[0] + w * tx + y * tz - z * ty, v.v[1] + w * ty + z * tx - x * tz, v.v[2] + w * tz + x * ty - y * tx}};
}

Quat quat_multiply(Quat a, Quat b)
{
    double ax = a.v[0], ay = a.v[1], az = a.v[2], aw = a.v[3], bx = b.v[0], by = b.v[1], bz = b.v[2], bw = b.v[3];
    return (Quat){{
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    }};
}

Quat quat_inverse(Quat q) { return (Quat){{-q.v[0], -q.v[1], -q.v[2], q.v[3]}}; }

Quat quat_unit(Quat q)
{
    double squares[4];
    for (int k = 0; k < 4; k++) {
        squares[k] = q.v[k] * q.v[k];
    }
    double length = pow(total(squares, 4), 0.5);
    NEED(length != 0, "a rotation has no length");
    return (Quat){{q.v[0] / length, q.v[1] / length, q.v[2] / length, q.v[3] / length}};
}

Place *world_of(const int *parents, const Place *pose, size_t count)
{
    Place *out = mem(count, sizeof *out);
    for (size_t i = 0; i < count; i++) {
        NEED(parents[i] < (int)i, "a joint comes before its parent");
        out[i] = pose[i];
        if (parents[i] >= 0) {
            const Place *base = &out[parents[i]];
            out[i].at = vec_add(base->at, quat_rotate(base->turn, pose[i].at));
            out[i].turn = quat_unit(quat_multiply(base->turn, pose[i].turn));
        }
    }
    return out;
}

void quat_rows(Quat q, double out[static 3][3])
{
    double x = q.v[0], y = q.v[1], z = q.v[2], w = q.v[3];
    double n = 2 / (x * x + y * y + z * z + w * w);
    double turn[3][3] = {
        {1 - n * (y * y + z * z), n * (x * y - z * w), n * (x * z + y * w)},
        {n * (x * y + z * w), 1 - n * (x * x + z * z), n * (y * z - x * w)},
        {n * (x * z - y * w), n * (y * z + x * w), 1 - n * (x * x + y * y)},
    };
    memcpy(out, turn, sizeof turn);
}
