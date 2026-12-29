/* The light of the Turok 2 arenas.
 *
 * The authentic values are read from the user's cartridge, so none is tracked. They hold for Turok 2 only. A 100 byte region record holds
 * the fog colour at byte 0, the colour under water at byte 4, the depth at which fog starts at byte 8 and under water at byte 12, and the
 * far plane at byte 16 and under water at byte 24. The words at bytes 20 and 28 are the field of view. Fog ends at depth 1000 of the
 * screen and never starts after 995. The near plane is 16 units. The screen is cleared with the fog colour. Bytes 10 to 12 of the light
 * block of an archive are the colour of one directional light, bytes 13 to 15 the ambient colour and bytes 17 to 19 the direction towards
 * that light. The level turns z over, and the light with it.
 *
 * That light falls on what moves. The scenery has another one: the cartridge gives each corner the sum of the light volumes that it lies in
 * while it loads the level. A volume is a box, turned about z, y and then x. Its strength falls from its middle to its rim, by its shape,
 * and rises over its edge. A part of it reaches each face, and the rest only one that looks to where the light comes from. */
#include <math.h>

#include "core/light_rig.h"
#include "core/light_scene.h"
#include "core/n64fog.h"
#include "core/number.h"
#include "games/turok2/turok2.h"

static const double NEAR = 16;
static const double STRAIGHT = 0.01; /* radians up to which the cartridge takes a volume for one that is not turned */
static const double DARKEST = 5, BRIGHTEST = 255;
enum { STEPS = 64 }; /* of the tables from which the cartridge takes its roots */

/* A place turned from one axis towards another. */
static Vec turned(Vec v, int from, int to, double angle)
{
    double a = v.v[from], b = v.v[to];
    v.v[from] = a * cos(angle) - b * sin(angle);
    v.v[to] = a * sin(angle) + b * cos(angle);
    return v;
}

enum { X, Y, Z };

/* A way of the level along the sides of a volume, where 1 is half a side. */
static Vec into(const LightVolume *volume, Vec way)
{
    const double *turn = volume->turn.v;
    bool straight = fabs(turn[X]) <= STRAIGHT && fabs(turn[Y]) <= STRAIGHT && fabs(turn[Z]) <= STRAIGHT;
    if (volume->shape != LIGHT_BOX && !straight) { /* the turns of a box are those of its light */
        way = turned(turned(turned(way, Y, Z, -turn[X]), Z, X, -turn[Y]), X, Y, -turn[Z]);
    }
    return (Vec){{way.v[X] / volume->size.v[X], way.v[Y] / volume->size.v[Y], way.v[Z] / volume->size.v[Z]}};
}

static double stepped(double square) { return floor(square * STEPS) / STEPS; }

/* How far out a place of a volume lies, from 0 in its middle to 1 at its rim. More than 1 is outside. */
static double way_out(int shape, Vec at)
{
    double most = fmax(fabs(at.v[X]), fmax(fabs(at.v[Y]), fabs(at.v[Z]))), beside = at.v[Y] * at.v[Y] + at.v[Z] * at.v[Z];
    if (most >= 1) {
        return INFINITY;
    }
    switch (shape) {
    case LIGHT_BALL:
        return vec_dot(at, at) > 1 ? INFINITY : sqrt(sqrt(stepped(vec_dot(at, at))));
    case LIGHT_CONE:
        return at.v[X] <= 0 || at.v[X] * at.v[X] < beside ? INFINITY : sqrt(stepped(beside)) / at.v[X];
    default:
        return most;
    }
}

/* The strength of a volume at a corner. */
static double strength(const LightVolume *volume, Vec at, Vec normal)
{
    Vec place = into(volume, vec_minus(at, volume->at)), way = place;
    double out = way_out(volume->shape, place);
    if (out > 1) {
        return 0;
    }
    if (volume->shape == LIGHT_BOX) { /* its first angle leans the light about z, and its third one is not used */
        way = turned(turned((Vec){{0, -1, 0}}, X, Y, volume->turn.v[X]), Z, X, volume->turn.v[Y]);
    }
    double facing = fmax(0, -vec_dot(unit_vec(way), unit_vec(into(volume, normal))));
    double near = 1 - out < volume->edge ? (1 - out) / volume->edge : 1;
    return fmax(0, near * (volume->flat + facing * (1 - volume->flat)));
}

Vec lights_colour(const LightVolumes *lights, Vec at, Vec normal)
{
    Vec out = {0};
    for (size_t i = 0; i < lights->count; i++) {
        const LightVolume *volume = &lights->items[i];
        double share = strength(volume, at, normal);
        out = vec_add(out, vec_scaled(volume->colour, volume->dark ? -share : share));
    }
    for (int k = 0; k < 3; k++) {
        out.v[k] = floor(fmin(fmax(out.v[k], DARKEST), BRIGHTEST));
    }
    return out;
}

/* The way from the level to its light, which does not have the length 1. */
static Vec towards(const Archive *archive)
{
    return (Vec){{s8(archive->light, 17), s8(archive->light, 18), -s8(archive->light, 19)}};
}

/* A way in metres, turned and scaled as the object is. */
static Vec along(const Matrix *matrix, Vec way)
{
    return vec_minus(matrix_apply(matrix, way), (Vec){{matrix->v[0][3], matrix->v[1][3], matrix->v[2][3]}});
}

void lights_paint(PlacedObject *placed, const Archive *archive, const Thing *thing, double metres)
{
    const LightVolumes *lights = thing->lights ? thing->lights : &archive->lights;
    NEED(archive->lights.count, "%s holds no light volume", archive->name);
    Vec light = unit_vec(towards(archive));
    for (size_t b = 0; b < placed->batches.count; b++) {
        Batch *batch = &placed->batches.items[b];
        Vec *paint = mem(batch->corner_count, sizeof *paint);
        Doubles drawn = level_normals(batch);
        for (size_t i = 0; i < batch->corner_count; i++) {
            const Corner *corner = &batch->corners[i];
            Vec at = matrix_apply(&placed->matrix, corner->position), normal = along(&placed->matrix, corner->normal);
            Vec colour = lights_colour(lights, level_metres(at, 1 / metres), level_metres(normal, 1 / metres));
            Vec shown = along(&placed->matrix, (Vec){{drawn.items[3 * i], drawn.items[3 * i + 1], drawn.items[3 * i + 2]}});
            double facing = fmax(0, vec_dot(unit_vec(shown), light));
            for (size_t k = 0; k < 3; k++) {
                double rig = fmin(1, (u8(archive->light, 13 + k) + u8(archive->light, 10 + k) * facing) / BRIGHTEST);
                NEED(rig > 0, "%s has a rig without light", archive->name);
                paint[i].v[k] = rounded(colour.v[k] / BRIGHTEST / rig, 5);
            }
        }
        batch->paint = paint;
    }
}

static Json *region_fog(Bytes region, bool under, double metres)
{
    return fog_of(region, under ? 4 : 0, be32(region, under ? 12 : 8), NEAR, be_float(region, under ? 24 : 16), metres);
}

void turok2_lights(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file);
    NEED(spec->kind == JSON_OBJECT && spec->count == 2, "%s: needs region and dynamic", overlay->file);
    LevelFiles files = level_files(pack, overlay);
    const ArenaRow *arena = arena_row(json_get_text(files.level, "name"));
    Archive archive = turok2_archive(pack->source, arena->archive);
    int64_t number = json_get_int(spec, "region");
    NEED(number >= 0 && (size_t)number < archive.regions.count, "%s: %s has no region %lld", overlay->file, archive.name,
         (long long)number);
    Bytes region = archive.regions.items[number];
    Json *rig = authentic_rig(byte_colour(archive.light, 13), byte_colour(archive.light, 10), vec_scaled(towards(&archive), -1));
    double metres = arena_metres(arena);
    Json *above = region_fog(region, false, metres), *clear = json_get(above, "color");
    Json *air = JSON_NEW({"fog", above}, {"underwater", region_fog(region, true, metres)}, {"sampling", json_text("three-point")},
                         {"sky", JSON_NEW({"top", clear}, {"horizon", clear})});
    Json *sources = json_list();
    json_push(sources, overlay->row);
    json_push(sources, archive.source);
    light_rig_add(pack, &files, json_get(spec, "dynamic"), rig, air, sources);
}
