/* The weak light in the air of a level, for the things that move through it. It names no game.
 *
 * A probe stands every few metres. For six directions it holds what a surface with that normal would get there: the light of the sky, and
 * the light that the level gives back together with the light of the ground. Suns and lamps are left out, since the game lights a moving
 * body with those itself. A probe that stands inside a wall sees mostly the backs of surfaces, and is marked as not valid. A thin plate
 * has two faces in one place, back to back, and neither counts as the back of a wall. */
#ifndef CORE_LIGHT_AIR_H
#define CORE_LIGHT_AIR_H

#include "core/light_layers.h"

enum { FACES = 6 }; /* +x, -x, +y, -y, +z, -z */

typedef struct {
    bool valid;
    Vec sky[FACES], bounce[FACES];
} Probe;

typedef struct {
    Vec origin;
    double step;
    size_t count[3], probe_count, valid;
    const Probe *probes; /* x fastest, then y, then z */
} Air;

/* The most probes of a level. Their file then stays under the limit of the game for one file. */
enum { MOST_PROBES = 400000 };
/* The probes of a level that is baked already. The grid covers the box of the level and starts half a step inside. The steps of a level that
 * would hold too many probes are longer than asked. */
[[nodiscard]] Air air_measure(const Lit *lit, const Layers *layers, double step);

#endif
