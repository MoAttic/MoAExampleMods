#include "core/ladder.h"

#include <math.h>

#include "core/number.h"

static const double UPRIGHT = 0.35;  /* a face whose normal rises or sinks by less than this is a face to climb */
static const double STAND = 0.7;     /* a face whose normal rises by more than this is a floor */
static const double STEP = 0.6144;   /* metres that the game steps up or down */
static const double BESIDE = 1.25;   /* metres from a ladder to the middle of a fighter who stands clear of it and of the ledge */
static const double TOUCH = 1e-4;    /* metres within which two corners are one */

/* The faces of one ladder, or of all that are not yet looked at. */
typedef struct {
    const Triangle **items;
    size_t count, room;
} Rungs;

static bool touch(const Triangle *a, const Triangle *b)
{
    for (int i = 0; i < 9; i++) {
        if (vec_apart(a->corner[i / 3], b->corner[i % 3]) < TOUCH) {
            return true;
        }
    }
    return false;
}

/* Takes one ladder out of the faces that are left. */
static Rungs take_ladder(Rungs *left)
{
    Rungs out = {0};
    PUSH(&out, left->items[--left->count]);
    for (size_t at = 0; at < out.count; at++) {
        for (size_t i = 0; i < left->count;) {
            if (touch(out.items[at], left->items[i])) {
                PUSH(&out, left->items[i]);
                left->items[i] = left->items[--left->count];
            } else {
                i++;
            }
        }
    }
    return out;
}

/* The highest floor within a step of a height. */
static bool floor_near(const Triangles *solid, double x, double z, double height, double *found)
{
    bool any = false;
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        Vec normal = triangle_normal(corner);
        double at;
        if (normal.v[1] > STAND * vec_length(normal) && triangle_over(corner, x, z, 1e-4, &at) && fabs(at - height) <= STEP &&
            (!any || at > *found)) {
            *found = at;
            any = true;
        }
    }
    return any;
}

/* The way that the largest upright face looks, level and of length 1. False without such a face. */
static bool way_of(const Rungs *faces, double out[static 2])
{
    double largest = 0;
    for (size_t i = 0; i < faces->count; i++) {
        Vec normal = triangle_normal(faces->items[i]->corner);
        double size = vec_length(normal), level = length_of((double[]){normal.v[0], normal.v[2]}, 2);
        if (fabs(normal.v[1]) < UPRIGHT * size && size > largest) {
            largest = size;
            out[0] = normal.v[0] / level;
            out[1] = normal.v[2] / level;
        }
    }
    return largest > 0;
}

static bool looks(const Rungs *faces, const double way[static 2])
{
    for (size_t i = 0; i < faces->count; i++) {
        Vec normal = triangle_normal(faces->items[i]->corner);
        if (normal.v[0] * way[0] + normal.v[2] * way[1] > 0.99 * vec_length(normal)) {
            return true;
        }
    }
    return false;
}

static Json *ladder_row(const Triangles *solid, const Rungs *faces)
{
    double way[2], low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
    if (!way_of(faces, way)) {
        return nullptr;
    }
    for (size_t i = 0; i < 9 * faces->count; i++) {
        double value = faces->items[i / 9]->corner[i / 3 % 3].v[i % 3];
        low[i % 3] = fmin(low[i % 3], value);
        high[i % 3] = fmax(high[i % 3], value);
    }
    double x = (low[0] + high[0]) / 2, z = (low[2] + high[2]) / 2, thick = 0;
    for (size_t i = 0; i < 3 * faces->count; i++) {
        Vec at = faces->items[i / 3]->corner[i % 3];
        thick = fmax(thick, fabs((at.v[0] - x) * way[0] + (at.v[2] - z) * way[1]));
    }
    for (int side = 1; side >= -1; side -= 2) {
        const double out[] = {side * way[0], side * way[1]};
        double away = thick + BESIDE, foot, head;
        if (looks(faces, out) && floor_near(solid, x + away * out[0], z + away * out[1], low[1], &foot) &&
            floor_near(solid, x - away * out[0], z - away * out[1], high[1], &head) && head > foot + STEP) {
            const double ends[2][3] = {{rounded(x + away * out[0], 4), rounded(foot, 4), rounded(z + away * out[1], 4)},
                                       {rounded(x - away * out[0], 4), rounded(head, 4), rounded(z - away * out[1], 4)}};
            return JSON_NEW({"foot", json_floats(ends[0], 3)}, {"head", json_floats(ends[1], 3)});
        }
    }
    return nullptr;
}

Json *ladder_rows(const Triangles *solid, int climb)
{
    Rungs left = {0};
    Json *out = json_list();
    for (size_t i = 0; i < solid->count; i++) {
        if (solid->items[i].surface == climb) {
            PUSH(&left, &solid->items[i]);
        }
    }
    while (left.count) {
        Rungs ladder = take_ladder(&left);
        Json *row = ladder_row(solid, &ladder);
        if (row) {
            json_push(out, row);
        }
    }
    return out;
}

void ladder_ways(NavMesh *mesh, const Json *level)
{
    const Json *rows = json_find(level, "ladders");
    size_t count = rows ? rows->count : 0;
    NavLink *links = mem(mesh->link_count + count, sizeof *links);
    for (size_t i = 0; i < mesh->link_count; i++) {
        links[i] = mesh->links[i];
    }
    for (size_t i = 0; i < count; i++) {
        NavLink *way = &links[mesh->link_count + i];
        *way = (NavLink){.kind = NAV_LADDER, .both = true};
        json_numbers(json_get(rows->items[i], "foot"), way->start.v, 3);
        json_numbers(json_get(rows->items[i], "head"), way->end.v, 3);
    }
    mesh->links = links;
    mesh->link_count += count;
}
