/* Traces rays through the triangles of a light scene. It uses no trigonometry, so every machine gets the same bits.
 *
 * A tree of boxes holds the triangles. A ray only opens a box that it enters. A cut out pixel of a picture lets a ray pass. */
#ifndef CORE_RAYS_H
#define CORE_RAYS_H

#include "core/light_scene.h"

/* One triangle of one instance, in metres. */
typedef struct {
    Vec corner[3], normal[3];
    double uv[3][2];
    int material, instance;
    bool moving;
} SceneFace;

typedef struct {
    SceneFace *items;
    size_t count, room;
} SceneFaces;

/* Every triangle of every instance. */
[[nodiscard]] SceneFaces scene_faces(const Scene *scene);
/* The vector at length 1, or zero when it has none. */
[[nodiscard]] Vec unit_vec(Vec v);

typedef struct Tracer Tracer;
/* The still triangles of a scene. A moving one casts no shadow, since the bake does not know where it stands. */
[[nodiscard]] Tracer *tracer_open(const Scene *scene, const SceneFaces *faces);

typedef struct {
    double distance, u, v; /* the distance is in lengths of the ray */
    size_t face;
} Hit;

/* The nearest hit within reach, or any hit. The way need not have the length 1. */
[[nodiscard]] bool tracer_hit(const Tracer *tracer, Vec origin, Vec way, double reach, bool any, Hit *hit);

#endif
