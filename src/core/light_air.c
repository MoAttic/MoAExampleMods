#include "core/light_air.h"

#include <math.h>

#include "core/light_look.h"
#include "core/parallel.h"

static const double FAR = 1e30, LONGER = 0.25; /* metres by which the steps of a large level grow */
static const Vec NORMALS[FACES] = {{{1, 0, 0}}, {{-1, 0, 0}}, {{0, 1, 0}}, {{0, -1, 0}}, {{0, 0, 1}}, {{0, 0, -1}}};

typedef struct {
    const Lit *lit;
    const Air *air;
    const double *light; /* of all parts together */
    Probe *probes;
} Measure;

/* What a surface with one normal gets at a place. */
static void face_light(const Measure *measure, Vec place, size_t number, Probe *out)
{
    const Lit *lit = measure->lit;
    const LightProfile *profile = lit->profile;
    Vec normal = NORMALS[number], axes[2], back = {0};
    double open = 0, up = (1 + normal.v[1]) / 2, rays = (double)profile->rays;
    turned_axes(normal, (unsigned)number, axes);
    for (size_t i = 0; i < profile->rays; i++) {
        const double *d = lit->directions[i].v;
        Hit hit;
        if (!tracer_hit(lit->tracer, place, along_axes(axes, normal, d[0], d[1], d[2]), FAR, &hit)) {
            open += 1;
            continue;
        }
        open += fmin(hit.distance / profile->reach, 1);
        Vec light = texel_light(measure->light, charts_texel(&lit->charts, hit.face, hit.u, hit.v));
        const Vec *albedo = &lit->scene->materials[lit->scene->faces.items[hit.face].material].albedo;
        for (int k = 0; k < 3; k++) {
            back.v[k] += light.v[k] * albedo->v[k];
        }
    }
    double part = look_sky(open / rays, profile->contact);
    out->sky[number] = vec_scaled(profile->sky, part * up);
    out->bounce[number] = vec_add(vec_scaled(back, 1 / rays), vec_scaled(profile->ground, part * (1 - up)));
}

static void measure_probe(void *context, size_t number)
{
    const Measure *measure = context;
    const Air *air = measure->air;
    size_t x = number % air->count[0], y = number / air->count[0] % air->count[1], z = number / air->count[0] / air->count[1];
    Vec place = vec_add(air->origin, (Vec){{air->step * (double)x, air->step * (double)y, air->step * (double)z}});
    Probe *out = &measure->probes[number];
    out->valid = !lit_inside(measure->lit, place);
    for (size_t i = 0; out->valid && i < FACES; i++) {
        face_light(measure, place, i, out);
    }
}

/* A grid over the box of a level. */
static Air grid_of(Vec low, Vec high, double step)
{
    Air out = {.step = step, .probe_count = 1};
    for (int k = 0; k < 3; k++) {
        out.origin.v[k] = low.v[k] + step / 2;
        out.count[k] = (size_t)fmax(1, ceil((high.v[k] - low.v[k]) / step));
        out.probe_count *= out.count[k];
    }
    return out;
}

Air air_measure(const Lit *lit, const Layers *layers, double step)
{
    const SceneFaces *faces = &lit->scene->faces;
    Vec low = faces->items[0].corner[0], high = low;
    for (size_t i = 0; i < 9 * faces->count; i++) {
        double value = faces->items[i / 9].corner[i / 3 % 3].v[i % 3];
        low.v[i % 3] = fmin(low.v[i % 3], value);
        high.v[i % 3] = fmax(high.v[i % 3], value);
    }
    Air out = grid_of(low, high, step);
    while (out.probe_count > MOST_PROBES) {
        out = grid_of(low, high, out.step + LONGER);
    }
    Probe *probes = mem(out.probe_count, sizeof *probes);
    MemMark mark = mem_mark();
    size_t numbers = (size_t)3 * LIGHT_WIDTH * layers->height;
    double *light = mem(numbers, sizeof *light);
    for (size_t p = 0; p < PARTS; p++) {
        for (size_t i = 0; i < numbers; i++) {
            light[i] += layers->parts[p][i];
        }
    }
    Measure measure = {lit, &out, light, probes};
    parallel(out.probe_count, measure_probe, &measure);
    mem_free_since(mark);
    for (size_t i = 0; i < out.probe_count; i++) {
        out.valid += probes[i].valid;
    }
    NEED(out.valid, "every probe of the level stands in a wall");
    out.probes = probes;
    return out;
}
