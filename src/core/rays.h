/* Traces rays through the triangles of a light scene. It uses no trigonometry, so every machine gets the same bits.
 *
 * A tree of boxes holds the triangles, four to a leaf and four boxes to a node, so the compiler tests four at once. The boxes are narrow
 * numbers and a little too large, and the triangles are wide ones, so the tree never changes what a ray meets. A cut out pixel of a
 * picture lets a ray pass. Any number of threads may trace at once. */
#ifndef CORE_RAYS_H
#define CORE_RAYS_H

#include "core/light_scene.h"

typedef struct Tracer Tracer;
/* The still triangles of a scene. A moving one casts no shadow, since the bake does not know where it stands. */
[[nodiscard]] Tracer *tracer_open(const Scene *scene);

typedef struct {
    double distance, u, v; /* the distance is in lengths of the ray */
    size_t face;
} Hit;

/* The nearest hit within reach. The way need not have the length 1. Of two triangles at one distance the first one is hit. */
[[nodiscard]] bool tracer_hit(const Tracer *tracer, Vec origin, Vec way, double reach, Hit *hit);
/* Whether anything stands within reach. */
[[nodiscard]] bool tracer_blocked(const Tracer *tracer, Vec origin, Vec way, double reach);

#endif
