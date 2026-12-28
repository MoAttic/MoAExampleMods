/* The solid part of a Turok 2 level: the walked mesh with its water, and the walls that the scenery draws around it.
 *
 * The game holds a fighter by the edges of the walked mesh, and so does the arena. A ladder is an
 * upright part of the mesh with a flag of its own, and a fighter climbs it. In a story level what lies over a steep slide is out of reach,
 * and its ground is left out. A shot does not know the edges of the mesh. The drawn walls stop it, so each drawn face that is too steep to
 * stand on and higher than a step is solid too, and so is each drawn ceiling, which holds a swimmer in a flooded tunnel. The mesh ends up to
 * two metres before the walls. The cartridge stops a fighter there, and MonkeyWars would let him fall through the gap, so the drawn floors
 * of a match arena are solid too. A story level keeps the mesh alone, since its scenery goes on far beyond, and it leaves out what hangs
 * over its water, for one swims under a pier that is too low to walk under.
 *
 * The region of a floor may hurt whoever stands on it. The game knows harm only in water, so such a floor lies under a thin layer of it. */
#include <math.h>

#include "core/ladder.h"
#include "core/number.h"
#include "games/turok2/turok2.h"

static const uint32_t HURTS = 0x80000; /* flag of a region whose floor does the damage at its byte 80 */
static const double LAYER = 0.38;      /* metres of lava over a floor that hurts, where the scenery draws it */
/* Nothing holds on water or lava, and the rails of a ladder would shut a pocket beside it that no body fits in. */
enum { PICTURE_LAVA = 1027 };
static const int HOLDS_NOTHING[] = {681, PICTURE_LAVA, 1446};
static const double STEP = 0.6144, JUMP = 2; /* metres that the game steps up or down, and that a fighter jumps */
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

/* Whether a fighter gets from a triangle to its neighbour. Dry ground that is too steep to stand on and higher than a jump is a way down
 * only, so it is entered from its top. */
static bool gets_over(const Archive *archive, size_t number, size_t other, double metres)
{
    const Walked *from = &archive->triangles[number], *to = &archive->triangles[other];
    Vec corner[3];
    corners_of(archive, other, corner);
    double top = highest(corner), shared = -INFINITY;
    if (to->flags & WALKED_LADDER || is_wet(archive, other) || faces_up(corner) || (top - lowest(corner)) * metres <= JUMP) {
        return true;
    }
    for (int i = 0; i < 9; i++) {
        if (to->corner[i / 3] == from->corner[i % 3]) {
            shared = fmax(shared, corner[i / 3].v[1]);
        }
    }
    return shared > -INFINITY && (top - shared) * metres <= STEP;
}

/* The triangle over or under a place whose height is nearest to it. */
static size_t ground_under(const Archive *archive, Vec at, double *ground)
{
    int under = -1;
    double least = INFINITY;
    for (size_t i = 0; i < archive->triangle_count; i++) {
        Vec corner[3];
        double height;
        corners_of(archive, i, corner);
        if (triangle_over(corner, at.v[0], at.v[2], 1e-4, &height) && fabs(at.v[1] - height) < least) {
            least = fabs(at.v[1] - height);
            *ground = height;
            under = (int)i;
        }
    }
    NEED(under >= 0, "a start of %s at %g, %g, %g has no ground under it", archive->name, at.v[0], at.v[1], at.v[2]);
    return (size_t)under;
}

Starts ground_pickup_start(const Archive *archive, int number)
{
    NEED(number >= 0 && (size_t)number < archive->pickups.count, "%s has no pickup %d to start at", archive->name, number);
    Vec at = archive->pickups.items[number].at; /* a pickup hovers over its floor */
    (void)ground_under(archive, at, &at.v[1]);
    Starts out = {0};
    PUSH(&out, (Start){.row = number, .at = at});
    return out;
}

/* Marks the triangles that a fighter reaches over the neighbour links from the ground under the starts. */
static uint8_t *in_reach(const Archive *archive, const Starts *starts, double metres)
{
    uint8_t *found = mem(archive->triangle_count, 1);
    Ints stack = {0};
    for (size_t s = 0; s < starts->count; s++) {
        double ground;
        size_t under = ground_under(archive, starts->items[s].at, &ground);
        if (!found[under]) {
            found[under] = 1;
            PUSH(&stack, (int)under);
        }
    }
    while (stack.count) {
        size_t number = (size_t)stack.items[--stack.count];
        for (int k = 0; k < 3; k++) {
            int other = archive->triangles[number].neighbour[k];
            if (other != OPEN_EDGE && !found[other] && gets_over(archive, number, (size_t)other, metres)) {
                found[other] = 1;
                PUSH(&stack, other);
            }
        }
    }
    return found;
}

/* A corner of the walked mesh in metres, on whole source units of 2 cm from above. The source has edges that lean by a few millimetres.
 * The game cuts the ground around water into slabs at every corner and takes two pieces of water in a slab that thin for one over the
 * other. */
static Vec on_grid(Vec point, double metres)
{
    return level_metres((Vec){{(double)whole(point.v[0]), point.v[1], (double)whole(point.v[2])}}, metres);
}

static const double WADES = 0.41;    /* metres of water in which a fighter stands, as over the shelves of Fish in a Barrel */
static const double LEDGE = 2.2;     /* metres that a ledge at a ladder reaches out */
static const double INSIDE = 0.1; /* the part of the way from a corner to the middle of its triangle */

/* Points of a triangle to look up from: its middle and a place near each corner. */
static Vec look_from(const Vec corner[static 3], int k)
{
    Vec middle = vec_scaled(vec_add(vec_add(corner[0], corner[1]), corner[2]), 1 / 3.0);
    return k < 3 ? vec_add(corner[k], vec_scaled(vec_minus(middle, corner[k]), INSIDE)) : middle;
}

/* Whether a wet floor hangs whole over another one. The game takes one piece of water for each place on the plan, from the lowest bed up, so
 * the higher floor is a shelf in that water. */
static bool is_shelf(const Archive *archive, size_t number, double metres)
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
    NEED(covered == 0 || covered == 4, "%s: the wet floor %zu hangs over another one with a part of it", archive->name, number);
    return covered == 4;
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
    if (wet ? floor && is_shelf(archive, number, metres) : !hurts || !floor) {
        return false;
    }
    /* The drawn lava grows with the level. */
    double height = wet ? water_height(archive, number) * metres : highest(corner) * metres + LAYER * (metres / TUROK2_METRES);
    *out = (Layer){rounded(height, 4), hurts ? be16(region, 80) : 0};
    return true;
}

static bool lies_under(Layer a, Layer b) { return a.height < b.height || (a.height == b.height && a.damage < b.damage); }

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
    json_push(out, JSON_NEW({"solid", json_bool(true)}, {"climb", json_bool(true)}));
    for (size_t i = 0; i < layers->count; i++) {
        Json *row = JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(layers->items[i].height)});
        if (layers->items[i].damage > 0) {
            json_set(row, "damage", json_float(layers->items[i].damage));
        }
        json_push(out, row);
    }
    return out;
}

/* The way that a triangle looks, level and of length 1. */
static Vec outward(const Vec corner[static 3])
{
    Vec across = triangle_normal(corner);
    across.v[1] = 0;
    return vec_scaled(across, 1 / vec_length(across));
}

/* Whether deep water lies at a place, and its height. */
static bool deep_at(const Triangles *solid, const Layers *layers, Vec at, double *height)
{
    for (size_t i = 0; i < solid->count; i++) {
        const Triangle *t = &solid->items[i];
        double bed;
        if (t->surface >= SURFACES && faces_up(t->corner) && triangle_over(t->corner, at.v[0], at.v[2], 1e-4, &bed)) {
            *height = layers->items[t->surface - SURFACES].height;
            if (*height - bed > STEP && fabs(at.v[1] - *height) <= STEP) {
                return true;
            }
        }
    }
    return false;
}

/* Nobody climbs while he swims. The cartridge lets a swimmer take a ladder that starts at the water, so each such ladder gets a ledge just
 * under the surface, on which he stands first, and goes on down to it, for the game feels for a ladder at the feet. The foot of a ladder is
 * the triangle with two low corners. */
static void add_ledges(Triangles *solid, const Layers *layers)
{
    size_t count = solid->count;
    for (size_t i = 0; i < count; i++) {
        Triangle ladder = solid->items[i];
        for (int k = 0; k < 3 && ladder.surface == SURFACE_CLIMB; k++) {
            Vec a = ladder.corner[k], b = ladder.corner[(k + 1) % 3];
            double top = ladder.corner[(k + 2) % 3].v[1], height;
            Vec out = vec_scaled(outward(ladder.corner), LEDGE);
            Vec middle = vec_add(vec_scaled(vec_add(a, b), 0.5), vec_scaled(out, 0.5));
            if (fabs(a.v[1] - b.v[1]) > STEP || top - fmax(a.v[1], b.v[1]) < STEP || !deep_at(solid, layers, middle, &height)) {
                continue;
            }
            Vec foot_a = a, foot_b = b;
            a.v[1] = b.v[1] = height - WADES;
            Vec c = vec_add(b, out), d = vec_add(a, out);
            PUSH(solid, (Triangle){.corner = {foot_a, a, b}, .surface = SURFACE_CLIMB});
            PUSH(solid, (Triangle){.corner = {foot_a, b, foot_b}, .surface = SURFACE_CLIMB});
            NEED(vec_dot(triangle_normal(solid->items[solid->count - 1].corner), out) > 0, "a ladder goes on down to its ledge turned away");
            PUSH(solid, (Triangle){.corner = {a, d, b}});
            PUSH(solid, (Triangle){.corner = {b, d, c}});
            NEED(faces_up(solid->items[solid->count - 1].corner) && faces_up(solid->items[solid->count - 2].corner),
                 "a ledge at a ladder does not look up");
        }
    }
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

/* Whether a floor that is no slope of a pipe lies at a place, give or take a step. */
static bool floor_at(const Triangles *solid, Vec at)
{
    static const double FLAT = 0.72; /* a bit under 45 degrees, where the bake takes no floor */
    double height;
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        Vec across = triangle_normal(corner);
        if (across.v[1] > FLAT * vec_length(across) && triangle_over(corner, at.v[0], at.v[2], 1e-3, &height) &&
            fabs(height - at.v[1]) <= STEP) {
            return true;
        }
    }
    return false;
}

/* Whether a body of the game stands at a place: a floor under it and no ceiling within its height, in its middle and at its sides. */
static bool body_stands(const Triangles *solid, const Json *at)
{
    static const double RADIUS = 0.8192, HEIGHT = 3.6864, sides[5][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    Vec feet;
    json_numbers(at, feet.v, 3);
    for (int k = 0; k < 5; k++) {
        Vec side = {{feet.v[0] + RADIUS * sides[k][0], feet.v[1], feet.v[2] + RADIUS * sides[k][1]}};
        if (!floor_at(solid, side) || ceiling_over(solid, side) < feet.v[1] + HEIGHT + STEP / 4) {
            return false;
        }
    }
    return true;
}

/* The finder of the core wants a face that looks level. A ladder that leans gets a small one at its lowest corner, inside its box. One
 * that ends in a pipe too low for a bot stays out, and a player still climbs it. */
Json *ground_ladders(const Triangles *solid)
{
    static const double SMALL = 0.01;
    Triangles all = {0};
    for (size_t i = 0; i < solid->count; i++) {
        Triangle t = solid->items[i];
        PUSH(&all, t);
        if (t.surface == SURFACE_CLIMB) {
            int low = t.corner[1].v[1] < t.corner[0].v[1] ? 1 : 0;
            low = t.corner[2].v[1] < t.corner[low].v[1] ? 2 : low;
            Vec at = t.corner[low], way = outward(t.corner), up = {{0, SMALL, 0}};
            Triangle mark = {.corner = {at, vec_add(at, vec_cross(up, way)), vec_add(at, up)}, .surface = SURFACE_CLIMB};
            PUSH(&all, mark);
        }
    }
    const Json *found = ladder_rows(&all, SURFACE_CLIMB);
    Json *out = json_list();
    for (size_t i = 0; i < found->count; i++) {
        if (body_stands(solid, json_get(found->items[i], "foot")) && body_stands(solid, json_get(found->items[i], "head"))) {
            json_push(out, found->items[i]);
        }
    }
    return out;
}

Triangles ground_walked(const Archive *archive, const Starts *starts, double pit, double metres, Json **surfaces)
{
    const uint8_t *chosen = starts->source ? nullptr : in_reach(archive, starts, metres);
    Layers layers = {0};
    Layer layer;
    for (size_t i = 0; i < archive->triangle_count; i++) {
        if ((!chosen || chosen[i]) && !(pit > 0 && is_lava(archive, i)) && layer_over(archive, i, metres, &layer)) {
            add_layer(&layers, layer);
        }
    }
    *surfaces = surface_rows(&layers);
    Triangles out = {0};
    for (size_t i = 0; i < archive->triangle_count; i++) {
        /* A fighter of the cartridge falls along the walls of the mesh. They stand up to half a metre before the drawn ones, and the pocket
         * between the two would catch a body, so a match arena has the drawn ones alone. */
        if (chosen ? !chosen[i] : (archive->triangles[i].flags & (WALKED_WALL | WALKED_LADDER)) == WALKED_WALL) {
            continue;
        }
        if (pit > 0 && is_lava(archive, i)) {
            continue;
        }
        Vec corner[3];
        corners_of(archive, i, corner);
        /* The z of the level turns over, so the corners change their order for a floor to face up. */
        Triangle triangle = {.corner = {on_grid(corner[0], metres), on_grid(corner[2], metres), on_grid(corner[1], metres)}};
        if (archive->triangles[i].flags & WALKED_LADDER) {
            triangle.surface = SURFACE_CLIMB;
        } else if (layer_over(archive, i, metres, &layer)) {
            triangle.surface = SURFACES + (int)layer_index(&layers, layer);
        }
        PUSH(&out, triangle);
    }
    add_ledges(&out, &layers);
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

void ground_add_covers(Triangles *solid, const Archive *archive, const ArenaRow *row)
{
    static const int halves[4][3] = {{0, 1, 2}, {0, 2, 3}, {0, 2, 1}, {0, 3, 2}};
    for (size_t i = 0; i < 4 * row->cover_count; i++) {
        const int *corner = row->covers[i / 4].corner;
        Triangle half = {0};
        for (int k = 0; k < 3; k++) {
            int number = corner[halves[i % 4][k]];
            NEED((size_t)number < archive->point_count && (size_t)corner[0] < archive->point_count, "%s has no corner %d to cover", row->id,
                 number);
            half.corner[k] = archive->points[number];
            half.corner[k].v[1] = archive->points[corner[0]].v[1];
            half.corner[k] = on_grid(half.corner[k], arena_metres(row));
        }
        PUSH(solid, half);
    }
}

/* Whether a part of a face lies over water. */
static bool over_water(const Triangles *walked, const Vec corner[static 3])
{
    for (size_t i = 0; i < 4 * walked->count; i++) {
        const Triangle *t = &walked->items[i / 4];
        Vec at = look_from(corner, (int)(i % 4));
        double height;
        if (t->surface >= SURFACES && triangle_over(t->corner, at.v[0], at.v[2], 1e-4, &height) && height < at.v[1]) {
            return true;
        }
    }
    return false;
}

void ground_add_drawn(Triangles *solid, const PlacedObjects *placed, const LevelPictures *pictures, bool match, double pit)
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
                bool floor = match && vec_length(triangle_normal(wall.corner)) > 0 && faces_up(wall.corner);
                bool hangs = !match && triangle_normal(wall.corner).v[1] < 0 && !upright(wall.corner) && over_water(&walked, wall.corner);
                if ((holds && !hangs && holds_back(wall.corner)) || (floor && !is_bed(&walked, wall.corner))) {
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
