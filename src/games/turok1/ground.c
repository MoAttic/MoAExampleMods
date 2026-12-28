/* The walked level: the collision mesh, its water surfaces, its faces to climb and the cut that makes the swimming arena. The stored
 * corner order already faces outward. The pool cut names island 0 of archive 4. */
#include <math.h>

#include "core/collision.h"
#include "core/ladder.h"
#include "core/number.h"
#include "core/seeds.h"
#include "games/turok1/turok1.h"

/* Flags of a walked triangle. WALL stands on the steep faces that join two floors. The game draws vines on the ones without the others,
 * and plain stone on the ones with BARE. */
enum { WET = 1, WALL = 8, NO_WAY = 0x40, BARE = 0x200 };
static const double MARGIN = 1500; /* source units (60 m) of shore that the swimming arena keeps around its pool */

static bool climbs(const Walked *t) { return (t->flags & (WET | WALL | NO_WAY | BARE)) == WALL; }

/* The triangles that neighbour links reach from a seed without leaving the allowed ones. */
static uint8_t *connected(const Level *level, size_t seed, const uint8_t *allowed, size_t *count)
{
    uint8_t *found = mem(level->triangle_count, 1);
    Ints stack = {0};
    found[seed] = 1;
    *count = 1;
    PUSH(&stack, (int)seed);
    while (stack.count) {
        const Walked *t = &level->triangles[stack.items[--stack.count]];
        for (int k = 0; k < 3; k++) {
            int other = t->neighbour[k];
            if (other != NO_NEIGHBOUR && !found[other] && (!allowed || allowed[other])) {
                found[other] = 1;
                ++*count;
                PUSH(&stack, other);
            }
        }
    }
    return found;
}

static void grow_box(Box *box, const Level *level, size_t triangle)
{
    for (int k = 0; k < 3; k++) {
        const double *at = level->points[level->triangles[triangle].corner[k]].v;
        *box = (Box){fmin(box->low_x, at[0]), fmin(box->low_z, at[2]), fmax(box->high_x, at[0]), fmax(box->high_z, at[2])};
    }
}

static const Box NOWHERE = {INFINITY, INFINITY, -INFINITY, -INFINITY};

uint8_t *level_pools(const Level *level, Box *box)
{
    size_t size, largest = 0;
    uint8_t *island = connected(level, 0, nullptr, &size), *wet = mem(level->triangle_count, 1);
    uint8_t *seen = mem(level->triangle_count, 1), *best = nullptr;
    for (size_t i = 0; i < level->triangle_count; i++) {
        wet[i] = island[i] && level->triangles[i].flags & WET;
    }
    for (size_t i = 0; i < level->triangle_count; i++) {
        if (!wet[i] || seen[i]) {
            continue;
        }
        uint8_t *pool = connected(level, i, wet, &size);
        for (size_t k = 0; k < level->triangle_count; k++) {
            seen[k] |= pool[k];
        }
        best = size > largest ? pool : best;
        largest = size > largest ? size : largest;
    }
    NEED(best, "island 0 holds no water");
    *box = NOWHERE;
    for (size_t i = 0; i < level->triangle_count; i++) {
        if (best[i]) {
            grow_box(box, level, i);
        }
    }
    *box = (Box){box->low_x - MARGIN, box->low_z - MARGIN, box->high_x + MARGIN, box->high_z + MARGIN};
    for (size_t i = 0; i < level->triangle_count; i++) {
        Box own = NOWHERE;
        grow_box(&own, level, i);
        island[i] = island[i] && own.low_x <= box->high_x && box->low_x <= own.high_x && own.low_z <= box->high_z &&
                    box->low_z <= own.high_z;
    }
    return island;
}

/* The height in source units of the water over a triangle with the water flag. A dry region on a shore may name the height of its
 * pool, so the flag alone says what is wet. */
static double water_height(const Level *level, size_t triangle)
{
    const Walked *t = &level->triangles[triangle];
    double height = be_float(level->infos.items[t->info], 32), floor = INFINITY;
    for (int k = 0; k < 3; k++) {
        floor = fmin(floor, level->points[t->corner[k]].v[1]);
    }
    NEED(height > floor, "triangle %zu carries the water flag and no water above its floor", triangle);
    return height;
}

Bytes level_collision(const Level *level, const uint8_t *chosen, const Vec *home, Json **surfaces, Json **ladders)
{
    Doubles levels = {0};
    int *number = mem(level->point_count, sizeof *number); /* the new number of a point plus one */
    size_t faces = 0, points = 0;
    for (size_t i = 0; i < level->triangle_count; i++) {
        if (chosen && !chosen[i]) {
            continue;
        }
        faces++;
        for (int k = 0; k < 3; k++) {
            number[level->triangles[i].corner[k]] = 1;
        }
        if (level->triangles[i].flags & WET) {
            double height = water_height(level, i);
            size_t at = 0;
            while (at < levels.count && levels.items[at] < height) {
                at++;
            }
            if (at == levels.count || levels.items[at] != height) {
                PUSH(&levels, height);
                memmove(levels.items + at + 1, levels.items + at, (levels.count - 1 - at) * sizeof *levels.items);
                levels.items[at] = height;
            }
        }
    }
    *surfaces = json_list();
    json_push(*surfaces, JSON_NEW({"solid", json_bool(true)}));
    for (size_t i = 0; i < levels.count; i++) {
        json_push(*surfaces, JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(rounded(levels.items[i] * TUROK1_METRES, 4))}));
    }
    int climb = (int)levels.count + 1;
    json_push(*surfaces, JSON_NEW({"solid", json_bool(true)}, {"climb", json_bool(true)}));
    Vec *used = mem(level->point_count, sizeof *used);
    for (size_t i = 0; i < level->point_count; i++) {
        if (number[i]) {
            used[points] = vec_scaled(level->points[i], TUROK1_METRES);
            number[i] = (int)++points;
        }
    }
    Face *rows = mem(faces, sizeof *rows);
    int *surface = mem(faces, sizeof *surface);
    size_t row = 0;
    for (size_t i = 0; i < level->triangle_count; i++) {
        if (chosen && !chosen[i]) {
            continue;
        }
        for (int k = 0; k < 3; k++) {
            rows[row].corner[k] = number[level->triangles[i].corner[k]] - 1;
        }
        for (size_t k = 0; level->triangles[i].flags & WET && k < levels.count; k++) {
            surface[row] = levels.items[k] == water_height(level, i) ? (int)k + 1 : surface[row];
        }
        surface[row] = climbs(&level->triangles[i]) ? climb : surface[row];
        row++;
    }
    Soup soup = {used, points, rows, surface, faces};
    /* A bot ladder stands between dry floors of the navmesh, or the game refuses the level. A fighter in water swims, and the navmesh
     * has no floor under its ladder. */
    Triangles solid = soup_triangles(&soup), dry = {0};
    const uint8_t *mine = home ? soup_island(&soup, nullptr, *home) : nullptr;
    for (size_t i = 0; i < solid.count; i++) {
        if ((!mine || mine[i]) && (solid.items[i].surface == 0 || solid.items[i].surface == climb)) {
            PUSH(&dry, solid.items[i]);
        }
    }
    *ladders = ladder_rows(&dry, climb);
    return collision_write(&soup);
}
