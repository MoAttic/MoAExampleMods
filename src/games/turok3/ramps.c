/* The ramps of a Turok 3 arena that lie right on the edge of what a fighter stands on. */
#include <math.h>

#include "games/turok3/turok3.h"

static const double TOUCH = 1e-4;              /* metres within which two corners are one */
static const double EVEN = 1e-5, STEEP = 4e-4; /* how far the rise of a normal lies over and under that of 45 degrees */
static const double EASE = 0.01;               /* metres that the top of a ramp sinks */

void ease_ramps(Triangles *solid)
{
    struct {
        Vec *items;
        size_t count, room;
    } tops = {0};
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        Vec normal = triangle_normal(corner);
        double top = fmax(fmax(corner[0].v[1], corner[1].v[1]), corner[2].v[1]);
        double over = normal.v[1] / vec_length(normal) - sqrt(0.5);
        for (int k = 0; k < 3 && over < EVEN && over > -STEEP; k++) {
            if (top - corner[k].v[1] < TOUCH) {
                PUSH(&tops, corner[k]);
            }
        }
    }
    for (size_t i = 0; i < 3 * solid->count; i++) {
        Vec *corner = &solid->items[i / 3].corner[i % 3];
        bool found = false;
        for (size_t k = 0; k < tops.count && !found; k++) {
            found = vec_apart(*corner, tops.items[k]) < TOUCH;
        }
        corner->v[1] -= found ? EASE : 0;
    }
}
