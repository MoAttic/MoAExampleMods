/* The solid part of a Turok 2 level: the walked mesh with its water, and the walls that the scenery draws around it.
 *
 * The game holds a fighter by the edges of the walked mesh, and so does the arena. A ladder is an upright part of the mesh with a flag of
 * its own. The cartridge climbs it, and in an arena it is a wall. A shot does not know the edges of the mesh. The drawn walls stop it, so
 * each drawn face that is too steep to stand on and higher than a step is solid too, and so is each drawn ceiling, which holds a swimmer in
 * a flooded tunnel. The mesh ends up to two metres before the walls. The cartridge stops a fighter there, and MonkeyWars would let him fall
 * through the gap, so the drawn floors are solid too.
 *
 * The region of a floor may hurt whoever stands on it. The game knows harm only in water, so such a floor lies under a thin layer of it. */
#include <math.h>

#include "core/number.h"
#include "games/turok2/turok2.h"

static const uint32_t HURTS = 0x80000; /* flag of a region whose floor does the damage at its byte 80 */
static const double LAYER = 0.38;      /* metres of lava over a floor that hurts, where the scenery draws it */
/* Nothing holds on water or lava, and the rails of a ladder would shut a pocket beside it that no body fits in. */
enum { PICTURE_LAVA = 1027 };
static const int HOLDS_NOTHING[] = {681, PICTURE_LAVA, 1446};
static const double STEP = 0.6144;           /* metres that the game steps up or down */
static const double STAND = 0.7;             /* a face whose normal points up less than this is too steep to stand on */
static const double BESIDE = 1;              /* metres before and behind a door where its floors are looked for */

static void corners_of(const Archive *archive, size_t number, Vec out[static 3])
{
    for (int k = 0; k < 3; k++) {
        out[k] = archive->points[archive->triangles[number].corner[k]];
    }
}

static double lowest(const Vec c[static 3]) { return fmin(fmin(c[0].v[1], c[1].v[1]), c[2].v[1]); }
static double highest(const Vec c[static 3]) { return fmax(fmax(c[0].v[1], c[1].v[1]), c[2].v[1]); }

static Bytes region_of(const Archive *archive, size_t number) { return archive->regions.items[archive->triangles[number].region]; }

/* What lies over a floor. Two layers with the same height and damage are one surface. */
typedef struct {
    double height, damage; /* metres, health */
} Layer;

typedef struct {
    Layer *items;
    size_t count, room;
} Layers;

static bool faces_up(const Vec corner[static 3])
{
    Vec across = triangle_normal(corner);
    return across.v[1] >= STAND * vec_length(across);
}

/* The height in source units of the water plane that a region names. */
static double water_height(const Archive *archive, size_t number) { return be_float(region_of(archive, number), 32); }

/* Whether a triangle lies in water. A dry region on a shore may name the height of its pool, so only a triangle with the water flag may be
 * wet. One with the flag and no water plane above it is dry. */
static bool is_wet(const Archive *archive, size_t number)
{
    Vec corner[3];
    corners_of(archive, number, corner);
    return archive->triangles[number].flags & WALKED_WET && water_height(archive, number) > lowest(corner);
}

/* A walked triangle in source units, with its corners on whole units of 2 cm from above. The source has edges that lean by a few
 * millimetres. The game cuts the ground around water into slabs at every corner and takes two pieces of water in a slab that thin for one
 * over the other. */
static Triangle on_grid(const Archive *archive, size_t number)
{
    Triangle out = {0};
    corners_of(archive, number, out.corner);
    for (int k = 0; k < 3; k++) {
        out.corner[k].v[0] = (double)whole(out.corner[k].v[0]);
        out.corner[k].v[2] = (double)whole(out.corner[k].v[2]);
    }
    return out;
}

static const double INSIDE = 0.1; /* the part of the way from a corner to the middle of its triangle */

/* Points of a triangle to look up from: its middle and a place near each corner. */
static Vec look_from(const Vec corner[static 3], int k)
{
    Vec middle = vec_scaled(vec_add(vec_add(corner[0], corner[1]), corner[2]), 1 / 3.0);
    return k < 3 ? vec_add(corner[k], vec_scaled(vec_minus(middle, corner[k]), INSIDE)) : middle;
}

/* How many of the four places that a wet floor is looked at from lie over another wet floor. */
static int places_over_water(const Archive *archive, size_t number, double metres)
{
    Vec corner[3], below[3];
    corners_of(archive, number, corner);
    int covered = 0;
    for (int k = 0; k < 4; k++) {
        /* The corners are looked at from inside, since a floor may touch the one below along an edge. */
        Vec at = look_from(corner, k);
        double x = at.v[0], z = at.v[2], height;
        for (size_t i = 0; i < archive->triangle_count; i++) {
            corners_of(archive, i, below);
            if (is_wet(archive, i) && faces_up(below) && triangle_over(below, x, z, 0, &height) &&
                (lowest(corner) - height) * metres > STEP) {
                covered++;
                break;
            }
        }
    }
    return covered;
}

/* Whether a triangle is the floor of a region that hurts. */
static bool is_lava(const Archive *archive, size_t number)
{
    Vec corner[3];
    corners_of(archive, number, corner);
    return be32(region_of(archive, number), 68) & HURTS && faces_up(corner);
}

/* The layer over a triangle. Only a floor that hurts has lava, and a wall of the same region stays dry. */
static bool layer_over(const Archive *archive, size_t number, double metres, Layer *out)
{
    Vec corner[3];
    corners_of(archive, number, corner);
    Bytes region = region_of(archive, number);
    bool hurts = be32(region, 68) & HURTS, wet = is_wet(archive, number), floor = faces_up(corner);
    if (!wet && (!hurts || !floor)) {
        return false;
    }
    /* The drawn lava grows with the level. */
    double height = wet ? water_height(archive, number) * metres : highest(corner) * metres + LAYER * (metres / TUROK2_METRES);
    *out = (Layer){rounded(height, 4), hurts ? be16(region, 80) : 0};
    return true;
}

static bool lies_under(Layer a, Layer b) { return a.height < b.height || (a.height == b.height && a.damage < b.damage); }

/* Twice the area of a triangle seen from above, positive or negative by the order of its corners. */
static double side_of(Vec a, Vec b, Vec p) { return (b.v[0] - a.v[0]) * (p.v[2] - a.v[2]) - (b.v[2] - a.v[2]) * (p.v[0] - a.v[0]); }

/* A convex part of a triangle. Three cuts add at most one corner each. */
typedef struct {
    Vec at[6];
    int count;
} Part;

/* The part on one side of the line from a to b, seen from above. */
static Part cut_off(const Part *part, Vec a, Vec b, double sign)
{
    Part out = {0};
    for (int i = 0; i < part->count; i++) {
        Vec here = part->at[i], next = part->at[(i + 1) % part->count];
        double from = sign * side_of(a, b, here), to = sign * side_of(a, b, next);
        if (from >= 0) {
            out.at[out.count++] = here;
        }
        if ((from > 0 && to < 0) || (from < 0 && to > 0)) {
            out.at[out.count++] = vec_add(here, vec_scaled(vec_minus(next, here), from / (from - to)));
        }
    }
    return out;
}

/* A part as triangles, without those that have no area from above. */
static void add_part(Triangles *out, const Part *part)
{
    for (int i = 2; i < part->count; i++) {
        if (fabs(side_of(part->at[0], part->at[i - 1], part->at[i])) >= 1) {
            PUSH(out, (Triangle){.corner = {part->at[0], part->at[i - 1], part->at[i]}});
        }
    }
}

/* Cuts a piece of a floor by the floor of another water under it: the part over that floor goes to dry, and the rest to wet. */
static void cut_piece(const Triangle *piece, const Triangle *bed, double floor, double metres, Triangles *wet, Triangles *dry)
{
    double turn = side_of(bed->corner[0], bed->corner[1], bed->corner[2]) < 0 ? -1 : 1, height;
    Part over = {{piece->corner[0], piece->corner[1], piece->corner[2]}, 3};
    Part around[3];
    for (int k = 0; k < 3; k++) {
        Vec a = bed->corner[k], b = bed->corner[(k + 1) % 3];
        around[k] = cut_off(&over, a, b, -turn);
        over = cut_off(&over, a, b, turn);
    }
    Triangles shared = {0};
    add_part(&shared, &over);
    bool below = false;
    for (size_t i = 0; i < shared.count; i++) {
        Vec middle = look_from(shared.items[i].corner, 3);
        below = below || (triangle_over(bed->corner, middle.v[0], middle.v[2], 1e-4, &height) && (floor - height) * metres > STEP);
    }
    if (!below) {
        PUSH(wet, *piece);
        return;
    }
    for (int k = 0; k < 3; k++) {
        add_part(wet, &around[k]);
    }
    add_part(dry, &over);
}

/* The pieces of a walked triangle that carry its layer and those that stay dry. The game takes one piece of water for each place on the
 * plan, from the lowest bed up. So a wet floor that hangs whole over another one is a shelf in that water. One that hangs over with a part
 * keeps its water, which may lie over more beds of the same water, and is dry where it lies over another water. */
static void divide(const Archive *archive, size_t number, double metres, Triangles *layered, Triangles *dry)
{
    Triangle all = on_grid(archive, number);
    Layer mine, theirs;
    Vec corner[3], below[3];
    corners_of(archive, number, corner);
    if (!layer_over(archive, number, metres, &mine)) {
        PUSH(dry, all);
        return;
    }
    int covered = is_wet(archive, number) && faces_up(corner) ? places_over_water(archive, number, metres) : 0;
    if (covered == 4) {
        PUSH(dry, all);
        return;
    }
    Triangles wet = {0};
    PUSH(&wet, all);
    for (size_t i = 0; covered && i < archive->triangle_count; i++) {
        corners_of(archive, i, below);
        if (!is_wet(archive, i) || !faces_up(below) || !layer_over(archive, i, metres, &theirs) ||
            (!lies_under(mine, theirs) && !lies_under(theirs, mine))) {
            continue;
        }
        Triangle bed = on_grid(archive, i);
        Triangles rest = {0};
        for (size_t k = 0; k < wet.count; k++) {
            cut_piece(&wet.items[k], &bed, lowest(corner), metres, &rest, dry);
        }
        wet = rest;
    }
    for (size_t k = 0; k < wet.count; k++) {
        PUSH(layered, wet.items[k]);
    }
}

static size_t layer_index(const Layers *layers, Layer layer)
{
    size_t at = 0;
    while (at < layers->count && lies_under(layers->items[at], layer)) {
        at++;
    }
    return at;
}

/* Each layer once, from low to high. */
static void add_layer(Layers *layers, Layer layer)
{
    size_t at = layer_index(layers, layer);
    if (at < layers->count && !lies_under(layer, layers->items[at])) {
        return;
    }
    PUSH(layers, layer);
    memmove(layers->items + at + 1, layers->items + at, (layers->count - 1 - at) * sizeof *layers->items);
    layers->items[at] = layer;
}

static Json *surface_rows(const Layers *layers)
{
    Json *out = json_list();
    json_push(out, JSON_NEW({"solid", json_bool(true)}));
    for (size_t i = 0; i < layers->count; i++) {
        Json *row = JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(layers->items[i].height)});
        if (layers->items[i].damage > 0) {
            json_set(row, "damage", json_float(layers->items[i].damage));
        }
        json_push(out, row);
    }
    return out;
}

/* The lowest ceiling over a place that a fighter fits under, or INFINITY. */
static double ceiling_over(const Triangles *solid, Vec at)
{
    double out = INFINITY, height;
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        if (triangle_normal(corner).v[1] < 0 && triangle_over(corner, at.v[0], at.v[2], 1e-4, &height) && height > at.v[1] + STEP) {
            out = fmin(out, height);
        }
    }
    return out;
}

static int surface_of_water(Json *surfaces, double height)
{
    for (size_t i = SURFACES; i < surfaces->count; i++) {
        if (json_get_number(surfaces->items[i], "water_y") == height && !json_find(surfaces->items[i], "damage")) {
            return (int)i;
        }
    }
    json_push(surfaces, JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(height)}));
    return (int)surfaces->count - 1;
}

/* Water that ends at the ceiling of a flooded room, or in the rock high over it, ends a little under that ceiling instead. The bake would
 * else take the surface for one that a bot swims on. A tunnel just under the surface keeps its water, for a swimmer comes up beside it. */
void ground_sink(Triangles *solid, Json *surfaces)
{
    static const double UNDER = 0.75, TOUCH = 0.05, HIGH = 3.6864; /* metres. The bake takes a ceiling within a step of a floor for ground */
    size_t count = solid->count;
    for (size_t i = 0; i < count; i++) {
        Triangle *bed = &solid->items[i]; /* not used after a push */
        if (bed->surface < SURFACES || json_find(surfaces->items[bed->surface], "damage")) {
            continue;
        }
        double water = json_get_number(surfaces->items[bed->surface], "water_y"), roof = -INFINITY;
        for (int k = 0; k < 4; k++) {
            roof = fmax(roof, ceiling_over(solid, look_from(bed->corner, k)));
        }
        if (fabs(roof - water) < TOUCH || water - roof > HIGH) {
            Triangle lid = {.corner = {bed->corner[0], bed->corner[2], bed->corner[1]}};
            bed->surface = surface_of_water(surfaces, rounded(roof - UNDER, 4));
            for (int k = 0; k < 3; k++) {
                lid.corner[k].v[1] = roof;
            }
            PUSH(solid, lid); /* a room may lie under two ceilings, and the water of the higher one ends in the rock over the lower one */
        }
    }
}

Triangles ground_walked(const Archive *archive, double pit, double metres, Json **surfaces)
{
    Layers layers = {0};
    Layer layer;
    for (size_t i = 0; i < archive->triangle_count; i++) {
        Triangles layered = {0}, dry = {0};
        if (!(pit > 0 && is_lava(archive, i)) && layer_over(archive, i, metres, &layer)) {
            divide(archive, i, metres, &layered, &dry);
            if (layered.count) {
                add_layer(&layers, layer);
            }
        }
    }
    *surfaces = surface_rows(&layers);
    Triangles out = {0};
    for (size_t i = 0; i < archive->triangle_count; i++) {
        /* A fighter of the cartridge falls along the walls of the mesh. They stand up to half a metre before the drawn ones, and the pocket
         * between the two would catch a body, so an arena has the drawn ones alone. */
        if ((archive->triangles[i].flags & (WALKED_WALL | WALKED_LADDER)) == WALKED_WALL) {
            continue;
        }
        if (pit > 0 && is_lava(archive, i)) {
            continue;
        }
        Triangles layered = {0}, dry = {0};
        if (archive->triangles[i].flags & WALKED_LADDER) {
            PUSH(&dry, on_grid(archive, i));
        } else {
            divide(archive, i, metres, &layered, &dry);
        }
        int surface = SURFACE_GROUND;
        if (layered.count) {
            NEED(layer_over(archive, i, metres, &layer), "%s: the triangle %zu has lost its layer", archive->name, i);
            surface = SURFACES + (int)layer_index(&layers, layer);
        }
        for (size_t k = 0; k < layered.count + dry.count; k++) {
            const Triangle *piece = k < layered.count ? &layered.items[k] : &dry.items[k - layered.count];
            /* The z of the level turns over, so the corners change their order for a floor to face up. */
            PUSH(&out, (Triangle){.corner = {level_metres(piece->corner[0], metres), level_metres(piece->corner[2], metres),
                                             level_metres(piece->corner[1], metres)},
                                  .surface = k < layered.count ? surface : SURFACE_GROUND});
        }
    }
    return out;
}

/* Whether a face is neither a floor nor a ceiling. */
static bool upright(const Vec corner[static 3])
{
    Vec across = triangle_normal(corner);
    return fabs(across.v[1]) < STAND * vec_length(across);
}

/* Whether a face is a wall that is higher than a step, or a ceiling. */
static bool holds_back(const Vec corner[static 3])
{
    Vec across = triangle_normal(corner);
    return vec_length(across) > 0 && (upright(corner) ? highest(corner) - lowest(corner) > STEP : across.v[1] < 0);
}

/* Whether a drawn floor is the bed of water or lava, which the walked mesh holds with its layer. */
static bool is_bed(const Triangles *walked, const Vec corner[static 3])
{
    Vec middle = vec_scaled(vec_add(vec_add(corner[0], corner[1]), corner[2]), 1 / 3.0);
    for (size_t i = 0; i < walked->count; i++) {
        const Triangle *t = &walked->items[i];
        double height;
        if (t->surface >= SURFACES && faces_up(t->corner) && triangle_over(t->corner, middle.v[0], middle.v[2], 1e-4, &height) &&
            fabs(height - middle.v[1]) <= STEP) {
            return true;
        }
    }
    return false;
}

void ground_add_drawn(Triangles *solid, const PlacedObjects *placed, const LevelPictures *pictures, double pit)
{
    const Triangles walked = *solid;
    for (size_t p = 0; p < placed->count; p++) {
        const PlacedObject *thing = &placed->items[p];
        for (size_t b = 0; b < thing->batches.count; b++) {
            const Batch *batch = &thing->batches.items[b];
            const LevelPicture *picture = level_picture(pictures, batch);
            bool holds = !(picture && picture->cutout);
            for (size_t k = 0; k < COUNT(HOLDS_NOTHING); k++) {
                holds = holds && batch->skin.texture != HOLDS_NOTHING[k];
            }
            bool bottom = pit > 0 && batch->skin.texture == PICTURE_LAVA;
            for (size_t f = 0; f < batch->faces.count && (holds || bottom); f++) {
                Triangle wall = {0};
                for (int k = 0; k < 3; k++) {
                    wall.corner[k] = matrix_apply(&thing->matrix, batch->corners[batch->faces.items[f].corner[k]].position);
                }
                if (bottom) {
                    for (int k = 0; k < 3; k++) {
                        wall.corner[k].v[1] -= pit;
                    }
                }
                bool floor = vec_length(triangle_normal(wall.corner)) > 0 && faces_up(wall.corner);
                if ((holds && holds_back(wall.corner)) || (floor && !is_bed(&walked, wall.corner))) {
                    PUSH(solid, wall);
                }
            }
        }
    }
}

bool ground_leads_on(const PlacedObject *door, const Triangles *floors)
{
    /* A door is wide along x or y of its object, and one walks through along the other one. */
    double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
    for (size_t b = 0; b < door->batches.count; b++) {
        for (size_t i = 0; i < 3 * door->batches.items[b].corner_count; i++) {
            double value = door->batches.items[b].corners[i / 3].position.v[i % 3];
            low[i % 3] = fmin(low[i % 3], value);
            high[i % 3] = fmax(high[i % 3], value);
        }
    }
    int through = high[0] - low[0] < high[1] - low[1] ? 0 : 1;
    Vec middle = matrix_apply(&door->matrix, (Vec){{(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, low[2]}});
    Vec way = {{door->matrix.v[0][through], door->matrix.v[1][through], door->matrix.v[2][through]}};
    double size = vec_length(way), reach = (high[through] - low[through]) / 2 * size + BESIDE;
    for (int side = -1; side <= 1; side += 2) {
        double x = middle.v[0] + side * reach * way.v[0] / size, z = middle.v[2] + side * reach * way.v[2] / size, height;
        bool found = false;
        for (size_t i = 0; i < floors->count; i++) {
            const Vec *corner = floors->items[i].corner;
            found = found || (triangle_normal(corner).v[1] > 0 && triangle_over(corner, x, z, 1e-4, &height) &&
                              fabs(height - middle.v[1]) <= 2 * STEP);
        }
        if (!found) {
            return false;
        }
    }
    return true;
}
