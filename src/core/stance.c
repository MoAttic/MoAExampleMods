#include "core/stance.h"

#include <math.h>
#include <string.h>

#include "core/common.h"
#include "core/skin.h"

static const double BENT = 0.1; /* the least sine of a bend that shows the plane of a limb */

static double dot(Vec a, Vec b) { return a.v[0] * b.v[0] + a.v[1] * b.v[1] + a.v[2] * b.v[2]; }

static Vec unit(Vec a) { return vec_scaled(a, 1 / vec_length(a)); }

/* A turn about a unit axis. */
static Quat about(Vec axis, double angle)
{
    double s = sin(angle / 2);
    return (Quat){{axis.v[0] * s, axis.v[1] * s, axis.v[2] * s, cos(angle / 2)}};
}

/* The turn that takes a direction and one across it to another such pair. */
static Quat onto(Vec from, Vec beside, Vec to, Vec beside_to)
{
    Vec axis = vec_cross(from, to);
    double sine = vec_length(axis);
    Quat first = about(sine > 1e-9 ? vec_scaled(axis, 1 / sine) : beside, atan2(sine, dot(from, to)));
    Vec rolled = quat_rotate(first, beside);
    return quat_multiply(about(to, atan2(dot(vec_cross(rolled, beside_to), to), dot(rolled, beside_to))), first);
}

/* Hangs one limb straight down. way is where its lower half goes as it bends. */
static void hang(const char *const *names, const int *parents, size_t count, Place *pose, const char *const part[static 3], Vec down,
                 Vec way)
{
    int upper = joint_index(names, count, part[0]), lower = joint_index(names, count, part[1]), end = joint_index(names, count, part[2]);
    NEED(parents[lower] == upper && parents[end] == lower && parents[upper] >= 0, "the limb %s, %s and %s is no chain", part[0], part[1],
         part[2]);
    const Place *at = world_of(parents, pose, count);
    Vec above = unit(vec_minus(at[lower].at, at[upper].at)), below = unit(vec_minus(at[end].at, at[lower].at));
    Vec aside = vec_minus(below, vec_scaled(above, dot(above, below)));
    NEED(vec_length(aside) >= BENT, "%s is straight, so nothing shows the way it bends", part[1]);
    Quat first = quat_multiply(onto(above, unit(aside), down, way), at[upper].turn);
    /* the lower half in the space of the upper one, turned in the plane of the bend until it goes on along it */
    Vec axis = quat_rotate(quat_inverse(at[upper].turn), unit(vec_cross(above, aside)));
    double bent = atan2(vec_length(aside), dot(above, below));
    pose[upper].turn = quat_unit(quat_multiply(quat_inverse(at[parents[upper]].turn), first));
    pose[lower].turn = quat_unit(quat_multiply(about(axis, -bent), pose[lower].turn));
}

Place *stance_of_limbs(const char *const *names, const int *parents, size_t count, const Place *pose, Vec down, Vec front)
{
    Place *out = mem(count, sizeof *out);
    memcpy(out, pose, count * sizeof *out);
    for (const char *side = "lr"; *side; side++) {
        const char *const arm[] = {text("upper_arm_%c", *side), text("forearm_%c", *side), text("hand_%c", *side)};
        const char *const leg[] = {text("thigh_%c", *side), text("shin_%c", *side), text("foot_%c", *side)};
        hang(names, parents, count, out, arm, down, front);
        hang(names, parents, count, out, leg, down, vec_scaled(front, -1));
    }
    return out;
}
