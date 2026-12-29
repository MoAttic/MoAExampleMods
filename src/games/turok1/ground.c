/* The walked level: the collision mesh, its water, its floors that hurt or kill and its faces to climb. The stored corner order already
 * faces outward.
 *
 * The word at byte 52 of a region info says what its ground does, as the game's own code reads it. A floor with the bit 0x80000 takes the
 * health at byte 64 in each span of seconds at byte 48. The bit 0x400000 marks lava. It tells the game that its player stands in lava,
 * and it takes no health by itself, so here only the other bit hurts. MonkeyWars knows harm only in water, so such a floor lies under a
 * thin layer of it. A floor with the bit 0x4000, or one that takes a whole life at once, kills. The schema has no field for that. So each
 * piece of such ground gets a point in the nav list of level.json, and the seeds of the arena name it to get a kill box. */
#include <math.h>

#include "core/collision.h"
#include "core/ladder.h"
#include "core/number.h"
#include "core/seeds.h"
#include "games/turok1/turok1.h"

/* Flags of a walked triangle. WALL stands on the steep faces that join two floors, and CLIMB on the faces that the game lets climb. */
enum { WET = 1, WALL = 8, CLIMB = 0x10 };
/* Flags of a region info. */
static const uint32_t KILLS = 0x4000, HURTS = 0x80000;
enum { WATER_AT = 32, SPAN_AT = 48, FLAGS_AT = 52, HARM_AT = 64, LIFE = 100 };
static const double LAYER = 9.5;  /* source units (0.38 m) of the layer over a floor that hurts */
static const double STAND = 0.7;  /* a face whose normal rises by more than this is a floor */
static const double UNDER = 25, OVER = 37.5; /* source units that a kill box reaches under and over its ground */
static const double CLEAR = 20.48;           /* source units that a kill box may reach over other ground: half of a fighter's width */

static bool climbs(const Walked *t) { return (t->flags & (WALL | CLIMB)) == (WALL | CLIMB); }

static bool is_level(const Level *level, const Walked *t)
{
    Vec corner[3] = {level->points[t->corner[0]], level->points[t->corner[1]], level->points[t->corner[2]]};
    Vec normal = triangle_normal(corner);
    return normal.v[1] > STAND * vec_length(normal);
}

/* The health that a floor takes in a second, or 0. */
static double harm_of(const Level *level, const Walked *t)
{
    Bytes info = level->infos.items[t->info];
    if (!(be32(info, FLAGS_AT) & HURTS) || !is_level(level, t)) {
        return 0;
    }
    double span = be_float(info, SPAN_AT);
    NEED(span > 0, "the region info %d hurts in spans of %g seconds", t->info, span);
    return be16(info, HARM_AT) / span;
}

static bool kills(const Level *level, const Walked *t)
{
    return is_level(level, t) && (be32(level->infos.items[t->info], FLAGS_AT) & KILLS || harm_of(level, t) >= LIFE);
}

/* Water, or the layer over a floor that hurts: its height in source units and its harm. */
typedef struct {
    double height, harm;
} Layer;

typedef struct {
    Layer *items;
    size_t count, room;
} Layers;

/* The layer over a triangle. A dry region on a shore may name the height of its pool, so only the flag makes water. In the archives 10,
 * 12 and 17 it also stands on 198 triangles that lie on or over their water, and those are dry. */
static bool layer_over(const Level *level, size_t number, Layer *out)
{
    const Walked *t = &level->triangles[number];
    double low = INFINITY, high = -INFINITY, harm = kills(level, t) ? 0 : harm_of(level, t);
    for (int k = 0; k < 3; k++) {
        low = fmin(low, level->points[t->corner[k]].v[1]);
        high = fmax(high, level->points[t->corner[k]].v[1]);
    }
    double water = be_float(level->infos.items[t->info], WATER_AT);
    if (t->flags & WET && water > low) {
        *out = (Layer){water, harm};
        return true;
    }
    *out = (Layer){high + LAYER, harm};
    return harm > 0;
}

static bool lies_under(Layer a, Layer b) { return a.height < b.height || (a.height == b.height && a.harm < b.harm); }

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
        Json *row = JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(rounded(layers->items[i].height * TUROK1_METRES, 4))});
        if (layers->items[i].harm > 0) {
            json_set(row, "damage", json_float(rounded(layers->items[i].harm, 4)));
        }
        json_push(out, row);
    }
    json_push(out, JSON_NEW({"solid", json_bool(true)}, {"climb", json_bool(true)}));
    return out;
}

/* The collision file under construction. A corner of one piece of ground has one number. */
typedef struct {
    struct {
        Vec *items;
        size_t count, room;
    } points;
    Faces faces;
    Ints surfaces;
} Mesh;

/* Adds triangles whose equal corners become one point, and which share none with what the mesh holds. */
static void add_piece(Mesh *mesh, const Triangles *piece)
{
    size_t first = mesh->points.count;
    for (size_t i = 0; i < piece->count; i++) {
        Face face = {0};
        for (int k = 0; k < 3; k++) {
            const double *at = piece->items[i].corner[k].v;
            size_t held = first;
            while (held < mesh->points.count && memcmp(mesh->points.items[held].v, at, sizeof mesh->points.items[held].v)) {
                held++;
            }
            if (held == mesh->points.count) {
                PUSH(&mesh->points, piece->items[i].corner[k]);
            }
            face.corner[k] = (int)held;
        }
        PUSH(&mesh->faces, face);
        PUSH(&mesh->surfaces, piece->items[i].surface);
    }
}

typedef struct {
    double low[3], high[3];
} Bounds;

static void grow(Bounds *box, const Level *level, int triangle)
{
    for (int i = 0; i < 9; i++) {
        double value = level->points[level->triangles[triangle].corner[i / 3]].v[i % 3];
        box->low[i % 3] = fmin(box->low[i % 3], value);
        box->high[i % 3] = fmax(box->high[i % 3], value);
    }
}

static Bounds bounds_of(const Level *level, const int *triangles, size_t count)
{
    Bounds out = {{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
    for (size_t i = 0; i < count; i++) {
        grow(&out, level, triangles[i]);
    }
    return out;
}

/* Whether the kill box over some ground would reach a fighter on other ground. */
static bool takes_more(const Level *level, const Bounds *box)
{
    for (size_t i = 0; i < level->triangle_count; i++) {
        const Walked *t = &level->triangles[i];
        if (!is_level(level, t) || kills(level, t)) {
            continue;
        }
        Bounds own = bounds_of(level, (int[]){(int)i}, 1);
        if (own.low[0] < box->high[0] - CLEAR && own.high[0] > box->low[0] + CLEAR && own.low[2] < box->high[2] - CLEAR &&
            own.high[2] > box->low[2] + CLEAR && own.low[1] <= box->high[1] + OVER && own.high[1] >= box->low[1] - UNDER) {
            return true;
        }
    }
    return false;
}

/* Halves some ground that kills across its longest way until the box over each part takes only that ground. Each part is a piece of its
 * own, with a point on it. */
static void add_pits(Mesh *mesh, Json *points, const Level *level, int *triangles, size_t count)
{
    Bounds box = bounds_of(level, triangles, count);
    if (count > 1 && takes_more(level, &box)) {
        int axis = 0;
        for (int k = 1; k < 3; k++) {
            axis = box.high[k] - box.low[k] > box.high[axis] - box.low[axis] ? k : axis;
        }
        double middle = (box.low[axis] + box.high[axis]) / 2;
        size_t first = 0;
        for (size_t i = 0; i < count; i++) {
            const int *corner = level->triangles[triangles[i]].corner;
            double at = (level->points[corner[0]].v[axis] + level->points[corner[1]].v[axis] + level->points[corner[2]].v[axis]) / 3;
            if (at < middle) {
                int other = triangles[first];
                triangles[first++] = triangles[i];
                triangles[i] = other;
            }
        }
        first = first == 0 || first == count ? count / 2 : first;
        add_pits(mesh, points, level, triangles, first);
        add_pits(mesh, points, level, triangles + first, count - first);
        return;
    }
    Triangles piece = {0};
    for (size_t i = 0; i < count; i++) {
        Triangle face = {.surface = 0};
        for (int k = 0; k < 3; k++) {
            face.corner[k] = vec_scaled(level->points[level->triangles[triangles[i]].corner[k]], TUROK1_METRES);
        }
        PUSH(&piece, face);
    }
    add_piece(mesh, &piece);
    const Vec *corner = piece.items[0].corner;
    double at[3];
    for (int k = 0; k < 3; k++) {
        at[k] = rounded((corner[0].v[k] + corner[1].v[k] + corner[2].v[k]) / 3, 4);
    }
    json_push(points, json_floats(at, 3));
}

/* Parts the ground that kills into what hangs together, and adds each part. */
static void add_killing(Mesh *mesh, Json *points, const Level *level, const Ints *killing)
{
    Ints left = {0};
    for (size_t i = 0; i < killing->count; i++) {
        PUSH(&left, killing->items[i]);
    }
    while (left.count) {
        Ints part = {0};
        uint8_t *joined = mem(level->point_count, 1);
        PUSH(&part, left.items[--left.count]);
        for (size_t at = 0; at < part.count; at++) {
            for (int k = 0; k < 3; k++) {
                joined[level->triangles[part.items[at]].corner[k]] = 1;
            }
            for (size_t i = 0; i < left.count;) {
                const int *corner = level->triangles[left.items[i]].corner;
                if (joined[corner[0]] || joined[corner[1]] || joined[corner[2]]) {
                    PUSH(&part, left.items[i]);
                    left.items[i] = left.items[--left.count];
                } else {
                    i++;
                }
            }
        }
        add_pits(mesh, points, level, part.items, part.count);
    }
}

Bytes level_collision(const Level *level, const Triangles *solid, const Vec *home, Ground *ground)
{
    Layers layers = {0};
    Layer layer;
    Ints killing = {0};
    int *number = mem(level->point_count, sizeof *number); /* the new number of a point plus one */
    for (size_t i = 0; i < level->triangle_count; i++) {
        if (kills(level, &level->triangles[i])) {
            PUSH(&killing, (int)i);
            continue;
        }
        for (int k = 0; k < 3; k++) {
            number[level->triangles[i].corner[k]] = 1;
        }
        if (layer_over(level, i, &layer)) {
            add_layer(&layers, layer);
        }
    }
    ground->surfaces = surface_rows(&layers);
    ground->pits = json_list();
    int climb = (int)layers.count + 1;
    Mesh mesh = {0};
    for (size_t i = 0; i < level->point_count; i++) {
        if (number[i]) {
            PUSH(&mesh.points, vec_scaled(level->points[i], TUROK1_METRES));
            number[i] = (int)mesh.points.count;
        }
    }
    for (size_t i = 0; i < level->triangle_count; i++) {
        const Walked *t = &level->triangles[i];
        if (kills(level, t)) {
            continue;
        }
        int surface = layer_over(level, i, &layer) ? (int)layer_index(&layers, layer) + 1 : 0;
        PUSH(&mesh.faces, ((Face){{number[t->corner[0]] - 1, number[t->corner[1]] - 1, number[t->corner[2]] - 1}}));
        PUSH(&mesh.surfaces, climbs(t) ? climb : surface);
    }
    add_killing(&mesh, ground->pits, level, &killing);
    add_piece(&mesh, solid);
    Soup soup = {mesh.points.items, mesh.points.count, mesh.faces.items, mesh.surfaces.items, mesh.faces.count};
    /* A bot ladder stands between dry floors of the navmesh, or the game refuses the level. A fighter in water swims, and the navmesh
     * has no floor under its ladder. */
    Triangles all = soup_triangles(&soup), dry = {0};
    const uint8_t *mine = home ? soup_island(&soup, nullptr, *home) : nullptr;
    for (size_t i = 0; i < all.count; i++) {
        if ((!mine || mine[i]) && (all.items[i].surface == 0 || all.items[i].surface == climb)) {
            PUSH(&dry, all.items[i]);
        }
    }
    ground->ladders = ladder_rows(&dry, climb);
    return collision_write(&soup);
}
