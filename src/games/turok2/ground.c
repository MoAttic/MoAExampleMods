/* The solid part of a Turok 2 level: the walked mesh with its water, and the walls that the scenery draws around it.
 *
 * The game holds a fighter by the edges of the walked mesh, and so does the arena. The arena marks no ladder, so what lies over one or
 * over a steep slide is out of reach, and its ground is left out. A shot does not know the edges of the mesh. The drawn walls stop it,
 * so each drawn face that is too steep to stand on and higher than a step is solid too. */
#include <math.h>

#include "core/number.h"
#include "games/turok2/turok2.h"

enum { WET = 1 }; /* flag of a walked triangle under water */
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

/* The height in source units of the water over a triangle with the water flag. A dry region on a shore may name the height of its
 * pool, so the flag alone says what is wet. */
static double water_height(const Archive *archive, size_t number)
{
    Vec corner[3];
    corners_of(archive, number, corner);
    double height = be_float(archive->regions.items[archive->triangles[number].region], 32);
    NEED(height > lowest(corner), "triangle %zu carries the water flag and no water above its floor", number);
    return height;
}

/* Whether a fighter gets from a triangle to its neighbour. Dry ground that is too steep to stand on and higher than a jump is a way down
 * only, so it is entered from its top. */
static bool gets_over(const Archive *archive, size_t number, size_t other)
{
    const Walked *from = &archive->triangles[number], *to = &archive->triangles[other];
    Vec corner[3];
    corners_of(archive, other, corner);
    Vec across = triangle_normal(corner);
    double top = highest(corner), shared = -INFINITY;
    if (to->flags & WET || across.v[1] >= STAND * vec_length(across) || (top - lowest(corner)) * TUROK2_METRES <= JUMP) {
        return true;
    }
    for (int i = 0; i < 9; i++) {
        if (to->corner[i / 3] == from->corner[i % 3]) {
            shared = fmax(shared, corner[i / 3].v[1]);
        }
    }
    return shared > -INFINITY && (top - shared) * TUROK2_METRES <= STEP;
}

/* Marks the triangles that a fighter reaches over the neighbour links from the ground under the starts. */
static uint8_t *in_reach(const Archive *archive, const Things *starts)
{
    uint8_t *found = mem(archive->triangle_count, 1);
    Ints stack = {0};
    for (size_t s = 0; s < starts->count; s++) {
        Vec at = starts->items[s].at;
        int under = -1;
        double least = INFINITY;
        for (size_t i = 0; i < archive->triangle_count; i++) {
            Vec corner[3];
            double height;
            corners_of(archive, i, corner);
            if (triangle_over(corner, at.v[0], at.v[2], 1e-4, &height) && fabs(at.v[1] - height) < least) {
                least = fabs(at.v[1] - height);
                under = (int)i;
            }
        }
        NEED(under >= 0, "a start of %s at %g, %g, %g has no ground under it", archive->name, at.v[0], at.v[1], at.v[2]);
        if (!found[under]) {
            found[under] = 1;
            PUSH(&stack, under);
        }
    }
    while (stack.count) {
        size_t number = (size_t)stack.items[--stack.count];
        for (int k = 0; k < 3; k++) {
            int other = archive->triangles[number].neighbour[k];
            if (other != OPEN_EDGE && !found[other] && gets_over(archive, number, (size_t)other)) {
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
static Vec on_grid(Vec point)
{
    return level_metres((Vec){{(double)whole(point.v[0]), point.v[1], (double)whole(point.v[2])}}, TUROK2_METRES);
}

Triangles ground_walked(const Archive *archive, const Things *starts, Json **surfaces)
{
    const uint8_t *chosen = in_reach(archive, starts);
    Doubles levels = {0};
    for (size_t i = 0; i < archive->triangle_count; i++) {
        if (!chosen[i] || !(archive->triangles[i].flags & WET)) {
            continue;
        }
        double height = water_height(archive, i);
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
    *surfaces = json_list();
    json_push(*surfaces, JSON_NEW({"solid", json_bool(true)}));
    for (size_t i = 0; i < levels.count; i++) {
        json_push(*surfaces, JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(rounded(levels.items[i] * TUROK2_METRES, 4))}));
    }
    Triangles out = {0};
    for (size_t i = 0; i < archive->triangle_count; i++) {
        if (!chosen[i]) {
            continue;
        }
        Vec corner[3];
        corners_of(archive, i, corner);
        /* The z of the level turns over, so the corners change their order for a floor to face up. */
        Triangle triangle = {.corner = {on_grid(corner[0]), on_grid(corner[2]), on_grid(corner[1])}};
        for (size_t k = 0; archive->triangles[i].flags & WET && k < levels.count; k++) {
            triangle.surface = levels.items[k] == water_height(archive, i) ? (int)k + 1 : triangle.surface;
        }
        PUSH(&out, triangle);
    }
    return out;
}

/* Whether a face is a wall that is higher than a step. */
static bool upright(const Vec corner[static 3])
{
    Vec across = triangle_normal(corner);
    double length = vec_length(across);
    return length > 0 && fabs(across.v[1]) < STAND * length && highest(corner) - lowest(corner) > STEP;
}

void ground_add_walls(Triangles *solid, const PlacedObjects *placed, const LevelPictures *pictures)
{
    for (size_t p = 0; p < placed->count; p++) {
        const PlacedObject *thing = &placed->items[p];
        for (size_t b = 0; b < thing->batches.count; b++) {
            const Batch *batch = &thing->batches.items[b];
            const LevelPicture *picture = level_picture(pictures, batch);
            for (size_t f = 0; f < batch->faces.count && !(picture && picture->cutout); f++) {
                Triangle wall = {0};
                for (int k = 0; k < 3; k++) {
                    wall.corner[k] = matrix_apply(&thing->matrix, batch->corners[batch->faces.items[f].corner[k]].position);
                }
                if (upright(wall.corner)) {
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
