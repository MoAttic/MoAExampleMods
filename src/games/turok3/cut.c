/* The cut of an arena: a box of the ground plan, in level metres, that bounds a part of a level too large for a match.
 *
 * The ground inside the box stays, cut off at its sides, and a wall closes each side. A wall is solid and not drawn. Scenery that reaches
 * into the box is drawn whole, and what lies wholly outside is left out. */
#include <math.h>

#include "games/turok3/turok3.h"

static const double ABOVE = 8; /* metres of wall over the highest solid place, more than the height of a fighter and his jump */

bool cut_reaches(const Cut *cut, Vec low, Vec high)
{
    return high.v[0] >= cut->x[0] && low.v[0] <= cut->x[1] && high.v[2] >= cut->z[0] && low.v[2] <= cut->z[1];
}

/* Keeps the part of each triangle that lies on one side of an edge of the box, as triangles. */
static Triangles keep(const Triangles *whole, int axis, double edge, double side)
{
    Triangles out = {0};
    for (size_t i = 0; i < whole->count; i++) {
        const Triangle *t = &whole->items[i];
        Vec kept[4];
        size_t count = 0;
        for (int k = 0; k < 3; k++) {
            Vec here = t->corner[k], next = t->corner[(k + 1) % 3];
            double a = side * (here.v[axis] - edge), b = side * (next.v[axis] - edge);
            if (a >= 0) {
                kept[count++] = here;
            }
            if ((a > 0 && b < 0) || (a < 0 && b > 0)) {
                kept[count++] = vec_add(here, vec_scaled(vec_minus(next, here), a / (a - b)));
            }
        }
        for (size_t k = 1; k + 1 < count; k++) {
            PUSH(&out, (Triangle){{kept[0], kept[k], kept[k + 1]}, t->surface});
        }
    }
    return out;
}

/* The wall on one side, which looks into the box: from a to b the box lies to the left. */
static void add_wall(Triangles *out, const double a[static 2], const double b[static 2], double low, double high)
{
    Vec foot = {{a[0], low, a[1]}}, head = {{a[0], high, a[1]}}, far = {{b[0], high, b[1]}}, end = {{b[0], low, b[1]}};
    PUSH(out, (Triangle){{foot, head, far}, SURFACE_GROUND});
    PUSH(out, (Triangle){{foot, far, end}, SURFACE_GROUND});
}

void cut_close(Triangles *solid, const Cut *cut)
{
    Triangles out = keep(solid, 0, cut->x[0], 1);
    out = keep(&out, 0, cut->x[1], -1);
    out = keep(&out, 2, cut->z[0], 1);
    out = keep(&out, 2, cut->z[1], -1);
    NEED(out.count, "the cut from x %g to %g and z %g to %g holds no ground", cut->x[0], cut->x[1], cut->z[0], cut->z[1]);
    double low = INFINITY, high = -INFINITY;
    for (size_t i = 0; i < 3 * out.count; i++) {
        double height = out.items[i / 3].corner[i % 3].v[1];
        low = fmin(low, height);
        high = fmax(high, height);
    }
    const double corners[4][2] = {{cut->x[0], cut->z[0]}, {cut->x[0], cut->z[1]}, {cut->x[1], cut->z[1]}, {cut->x[1], cut->z[0]}};
    for (int i = 0; i < 4; i++) {
        add_wall(&out, corners[i], corners[(i + 1) % 4], low, high + ABOVE);
    }
    *solid = out;
}
