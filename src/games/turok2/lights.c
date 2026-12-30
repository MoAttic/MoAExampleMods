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
 * and rises over its edge. A part of it reaches each face, and the rest only one that looks to where the light comes from. Where no volume
 * reaches, a corner has the darkest colour. An object of the scenery may add a colour of its own to the light of a vertex before the
 * light is cut to its range, and a vertex may keep its stored colour instead. The cartridge counts only the vertices that take light when
 * it lights them, but every vertex when it writes the colours, so the light of the k-th such vertex lands on vertex k. A volume that
 * flickers is painted with its stored colour, around which the game moves it, and the game then holds every corner of an object that it
 * reaches between 30 and 225. A side of no length holds no place. A level with no volume at all is lit by the sun instead.
 *
 * An instance, such as a platform, is lit as a whole: the volumes at one place in it become one ambient and one directional light, the
 * first ten of the grid cell that holds it. The cartridge does so in each picture, and here a platform keeps the light of the place where
 * it rests. */
#include <math.h>

#include "core/light_rig.h"
#include "core/light_scene.h"
#include "core/n64fog.h"
#include "core/number.h"
#include "games/turok2/turok2.h"

static const double NEAR = 16;
static const double STRAIGHT = 0.01; /* radians up to which the cartridge takes a volume for one that is not turned */
static const double DARKEST = 5, BRIGHTEST = 255;
static const double FLICKER_DARKEST = 30, FLICKER_BRIGHTEST = 225;
static const double SIDE_GREY = 56; /* of the sun on a corner that looks away from it, and the ambient colour it gives an instance */
static const Vec SUN = {{-42, 30, -36}}; /* towards the sun on an instance of a level with no volume */
static const double EDGE_OF_BOUNDS = 0.5; /* source units that the cartridge adds around the box of a scenery object */
enum { STEPS = 64 }; /* of the tables from which the cartridge takes its roots */
enum { MOST = 10, MOST_CORNER = 64 }; /* volumes that light one object, as a whole and corner by corner */

/* A place turned from one axis towards another. */
static Vec turned(Vec v, int from, int to, double angle)
{
    double a = v.v[from], b = v.v[to];
    v.v[from] = a * cos(angle) - b * sin(angle);
    v.v[to] = a * sin(angle) + b * cos(angle);
    return v;
}

enum { X, Y, Z };

/* The turns of a box are those of its light. */
static bool stands_straight(const LightVolume *volume)
{
    const double *turn = volume->turn.v;
    return volume->shape == LIGHT_BOX || (fabs(turn[X]) <= STRAIGHT && fabs(turn[Y]) <= STRAIGHT && fabs(turn[Z]) <= STRAIGHT);
}

/* A way of the level along the sides of a volume, where 1 is half a side. */
static Vec into(const LightVolume *volume, Vec way)
{
    const double *turn = volume->turn.v;
    if (!stands_straight(volume)) {
        way = turned(turned(turned(way, Y, Z, -turn[X]), Z, X, -turn[Y]), X, Y, -turn[Z]);
    }
    return (Vec){{way.v[X] / volume->size.v[X], way.v[Y] / volume->size.v[Y], way.v[Z] / volume->size.v[Z]}};
}

/* The other way round. */
static Vec out_of(const LightVolume *volume, Vec way)
{
    const double *turn = volume->turn.v;
    way = (Vec){{way.v[X] * volume->size.v[X], way.v[Y] * volume->size.v[Y], way.v[Z] * volume->size.v[Z]}};
    return stands_straight(volume) ? way : turned(turned(turned(way, X, Y, turn[Z]), Z, X, turn[Y]), Y, Z, turn[X]);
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

/* How much of a volume reaches a place, and along which of its own ways. */
static double reaches(const LightVolume *volume, Vec at, Vec *way)
{
    Vec place = into(volume, vec_minus(at, volume->at));
    double out = way_out(volume->shape, place);
    *way = unit_vec(place);
    if (volume->shape == LIGHT_BOX) { /* its first angle leans the light about z, and its third one is not used */
        *way = turned(turned((Vec){{0, -1, 0}}, X, Y, volume->turn.v[X]), Z, X, volume->turn.v[Y]);
    }
    return out > 1 ? 0 : 1 - out < volume->edge ? (1 - out) / volume->edge : 1;
}

/* The strength of a volume at a corner. */
static double strength(const LightVolume *volume, Vec at, Vec normal)
{
    Vec way;
    double near = reaches(volume, at, &way), facing = fmax(0, -vec_dot(way, unit_vec(into(volume, normal))));
    return near * (volume->flat + facing * (1 - volume->flat));
}

/* A colour as the cartridge stores it. */
static Vec cut_colour(Vec colour)
{
    for (int k = 0; k < 3; k++) {
        colour.v[k] = floor(fmin(fmax(colour.v[k], DARKEST), BRIGHTEST));
    }
    return colour;
}

static Vec summed_light(const LightVolumes *lights, Vec at, Vec normal)
{
    Vec out = {0};
    for (size_t i = 0; i < lights->count; i++) {
        const LightVolume *volume = &lights->items[i];
        double share = strength(volume, at, normal);
        out = vec_add(out, vec_scaled(volume->colour, volume->dark ? -share : share));
    }
    return out;
}

Vec lights_colour(const LightVolumes *lights, Vec at, Vec normal) { return cut_colour(summed_light(lights, at, normal)); }

/* The box around a volume, straight along the ways of the level. A box stands straight, for its angles turn its light alone. */
static void box_of(const LightVolume *volume, Vec *low, Vec *high)
{
    Vec reach = {0};
    for (int side = 0; side < 3; side++) {
        Vec way = {0};
        way.v[side] = volume->size.v[side];
        if (volume->shape != LIGHT_BOX) {
            way = turned(turned(turned(way, X, Y, volume->turn.v[Z]), Z, X, volume->turn.v[Y]), Y, Z, volume->turn.v[X]);
        }
        for (int k = 0; k < 3; k++) {
            reach.v[k] += fabs(way.v[k]);
        }
    }
    *low = vec_minus(volume->at, reach);
    *high = vec_add(volume->at, reach);
}

LightVolumes lights_at(const Archive *archive, Vec at)
{
    LightVolumes out = {0};
    for (size_t i = 0; i < archive->cells.count; i++) {
        const Cell *cell = &archive->cells.items[i];
        if (at.v[X] < cell->low_x || at.v[X] > cell->high_x || at.v[Z] < cell->low_z || at.v[Z] > cell->high_z) {
            continue;
        }
        for (size_t k = 0; k < cell->lights->count && out.count < MOST; k++) {
            Vec low, high;
            box_of(&cell->lights->items[k], &low, &high);
            bool inside = true;
            for (int axis = 0; axis < 3; axis++) {
                inside = inside && at.v[axis] >= low.v[axis] && at.v[axis] < high.v[axis];
            }
            if (inside) {
                PUSH(&out, cell->lights->items[k]);
            }
        }
        break;
    }
    return out;
}

LightVolumes lights_within(const LightVolumes *lights, const double box[static 6])
{
    LightVolumes out = {0};
    for (size_t i = 0; i < lights->count && out.count < MOST_CORNER; i++) {
        Vec low, high;
        box_of(&lights->items[i], &low, &high);
        bool reaching = true;
        for (int axis = 0; axis < 3; axis++) {
            reaching = reaching && low.v[axis] < box[3 + axis] && box[axis] < high.v[axis];
        }
        if (reaching) {
            PUSH(&out, lights->items[i]);
        }
    }
    return out;
}

WholeLight lights_whole(const LightVolumes *lights, Vec at)
{
    WholeLight out = {0};
    Vec behind = {0}, *ways = mem(lights->count + 1, sizeof *ways);
    double *shares = mem(lights->count + 1, sizeof *shares);
    for (size_t i = 0; i < lights->count; i++) {
        const LightVolume *volume = &lights->items[i];
        double near = reaches(volume, at, &ways[i]), sign = volume->dark ? -1 : 1, flat = volume->flat / 2;
        const double *colour = volume->colour.v;
        ways[i] = unit_vec(vec_scaled(out_of(volume, ways[i]), -1));
        out.ambient = vec_add(out.ambient, vec_scaled(volume->colour, sign * near * flat));
        near *= 1 - flat;
        out.towards = vec_add(out.towards, vec_scaled(ways[i], near * (colour[0] + colour[1] + colour[2])));
        shares[i] = sign * near;
    }
    out.towards = unit_vec(out.towards);
    for (size_t i = 0; i < lights->count; i++) { /* what comes from the side goes half to the light from all sides */
        double same = vec_dot(out.towards, ways[i]), aside = same < 0 ? 0.5 : (1 - same) / 2;
        out.diffuse = vec_add(out.diffuse, vec_scaled(lights->items[i].colour, (1 - aside) * shares[i]));
        behind = vec_add(behind, vec_scaled(lights->items[i].colour, aside * shares[i]));
    }
    out.ambient = vec_add(out.ambient, vec_scaled(behind, 0.5));
    for (int k = 0; k < 3; k++) {
        out.diffuse.v[k] += fmin(0, out.ambient.v[k]);
    }
    out.ambient = cut_colour(out.ambient);
    out.diffuse = cut_colour(out.diffuse);
    return out;
}

/* The colour of a corner of an object that is lit as a whole. */
static Vec whole_colour(const WholeLight *light, Vec normal)
{
    double facing = fmax(0, vec_dot(light->towards, unit_vec(normal)));
    Vec out = vec_add(light->ambient, vec_scaled(light->diffuse, facing));
    return (Vec){{fmin(BRIGHTEST, out.v[0]), fmin(BRIGHTEST, out.v[1]), fmin(BRIGHTEST, out.v[2])}};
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

/* A way or a place of a corner in the source units of the level. */
static Vec placed_at(const Matrix *matrix, const Corner *corner, double metres)
{
    return level_metres(matrix_apply(matrix, corner->position), 1 / metres);
}

static Vec placed_way(const Matrix *matrix, const Corner *corner, double metres)
{
    return level_metres(along(matrix, corner->normal), 1 / metres);
}

/* The grey of the sun on a corner of a level with no volume. The cartridge takes the way of the corner at the length it has there. */
static Vec sun_grey(const Archive *archive, Vec normal)
{
    Vec sun = unit_vec((Vec){{s8(archive->light, 17), s8(archive->light, 18), s8(archive->light, 19)}});
    double grey = SIDE_GREY + BRIGHTEST * fmax(0, vec_dot(normal, sun));
    return (Vec){{grey, grey, grey}};
}

void lights_paint(PlacedObject *placed, const Archive *archive, const Thing *thing, const Batch *lit, double metres)
{
    bool sunlit = !archive->lights.count && !archive->flat.count;
    LightVolumes reaching = archive->lights;
    if (thing->lights) {
        double box[6];
        for (int k = 0; k < 3; k++) {
            box[k] = thing->at.v[k] + thing->bounds[k] - EDGE_OF_BOUNDS;
            box[3 + k] = thing->at.v[k] + thing->bounds[3 + k] + EDGE_OF_BOUNDS;
        }
        reaching = lights_within(thing->lights, box);
    }
    bool flickering = false;
    for (size_t i = 0; i < reaching.count && !thing->whole; i++) {
        flickering = flickering || reaching.items[i].flickers;
    }
    Vec light = unit_vec(towards(archive));
    WholeLight whole = {0};
    if (thing->whole && sunlit) {
        whole = (WholeLight){{{SIDE_GREY, SIDE_GREY, SIDE_GREY}}, {{BRIGHTEST, BRIGHTEST, BRIGHTEST}}, unit_vec(SUN)};
    } else if (thing->whole) {
        Vec middle = vec_add(thing->at, (Vec){{0, thing->middle, 0}});
        LightVolumes near = lights_at(archive, middle);
        whole = lights_whole(&near, middle);
    }
    for (size_t b = 0; b < placed->batches.count; b++) {
        Batch *batch = &placed->batches.items[b];
        Vec *paint = mem(batch->corner_count, sizeof *paint);
        Doubles drawn = level_normals(batch);
        for (size_t i = 0; i < batch->corner_count; i++) {
            const Corner *corner = &batch->corners[i];
            Vec colour = {{corner->stored[0], corner->stored[1], corner->stored[2]}};
            if (!(corner->flags & VERTEX_KEEPS_COLOUR) && thing->whole) {
                colour = whole_colour(&whole, placed_way(&placed->matrix, corner, metres));
            } else if (!(corner->flags & VERTEX_KEEPS_COLOUR)) {
                Vec sum = {0};
                if (corner->vertex < lit->corner_count) { /* the light of the vertex that lands here */
                    const Corner *source = &lit->corners[corner->vertex];
                    Vec normal = placed_way(&placed->matrix, source, metres);
                    sum = sunlit ? sun_grey(archive, normal)
                                 : summed_light(&reaching, placed_at(&placed->matrix, source, metres), normal);
                }
                for (int k = 0; k < 3; k++) {
                    sum.v[k] += corner->added[k];
                }
                colour = cut_colour(sum);
            }
            for (int k = 0; k < 3 && flickering; k++) {
                colour.v[k] = fmin(fmax(colour.v[k], FLICKER_DARKEST), FLICKER_BRIGHTEST);
            }
            Vec shown = along(&placed->matrix,(Vec){{drawn.items[3 * i], drawn.items[3 * i + 1], drawn.items[3 * i + 2]}});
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

LevelLight turok2_region_light(const Archive *archive, Bytes region, double metres)
{
    Json *above = region_fog(region, false, metres), *clear = json_get(above, "color");
    Json *air = JSON_NEW({"fog", above}, {"underwater", region_fog(region, true, metres)}, {"sampling", json_text("three-point")},
                         {"sky", JSON_NEW({"top", clear}, {"horizon", clear})});
    return (LevelLight){byte_colour(archive->light, 13), byte_colour(archive->light, 10), vec_scaled(towards(archive), -1), air};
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
    LevelLight light = turok2_region_light(&archive, region, arena_metres(arena));
    Json *rig = authentic_rig(light.ambient, light.colour, light.travel);
    Json *sources = json_list();
    json_push(sources, overlay->row);
    json_push(sources, archive.source);
    light_rig_add(pack, &files, json_get(spec, "dynamic"), rig, light.air, sources);
}
