/* An arena that is a part of an archive: its ground ends at the sides of a box, and a wall stands on each side that the archive goes on
 * beyond. So no fighter leaves the box, and nobody sees where the scenery ends. */
#include <math.h>

#include "core/collision.h"
#include "core/number.h"
#include "games/turok1/turok1.h"

/* How far a player looks along a side, how far its wall stands over the ground there and how far it reaches under it, in source units. The
 * fog of the levels ends before 40 m, and a fighter who jumps has his eyes less than 6 m over the ground. */
static const double VIEW = 1000, OVER = 300, UNDER = 50;
static const double PANEL = 200;  /* source units: the longest side of a part of a wall */
static const double REPEAT = 100; /* source units after which the picture of a wall comes again */
static const double UPRIGHT = 0.35; /* a face whose normal rises or sinks by less than this is a wall */
enum { SIDES = 4, MOST_CORNERS = 3 + SIDES };

/* The sides of a box: low x, low z, high x, high z. */
static int axis_of(int side) { return side % 2 ? 2 : 0; }
static double limit_of(const Box *box, int side) { return ((double[]){box->x0, box->z0, box->x1, box->z1})[side]; }
/* How far a place lies inside of a side. */
static double depth(const Box *box, int side, Vec at) { return (side < 2 ? 1 : -1) * (at.v[axis_of(side)] - limit_of(box, side)); }

/* The points of the ground, with those where a side cuts an edge. Two triangles that share an edge share its point too. */
typedef struct {
    struct {
        Vec *items;
        size_t count, room;
    } points;
    struct {
        struct {
            int a, b, side, point;
        } *items;
        size_t count, room;
    } crossings;
} Seam;

static int crossing(Seam *seam, const Box *box, int side, int a, int b)
{
    if (a > b) {
        int other = a;
        a = b;
        b = other;
    }
    double from = depth(box, side, seam->points.items[a]), to = depth(box, side, seam->points.items[b]);
    if (from == 0 || to == 0) {
        return from == 0 ? a : b;
    }
    for (size_t i = 0; i < seam->crossings.count; i++) {
        const typeof(*seam->crossings.items) *held = &seam->crossings.items[i];
        if (held->a == a && held->b == b && held->side == side) {
            return held->point;
        }
    }
    Vec start = seam->points.items[a], way = vec_minus(seam->points.items[b], start);
    Vec at = vec_add(start, vec_scaled(way, from / (from - to)));
    at.v[axis_of(side)] = limit_of(box, side);
    int number = (int)seam->points.count;
    PUSH(&seam->points, at);
    PUSH(&seam->crossings, (typeof(*seam->crossings.items)){a, b, side, number});
    return number;
}

/* Clips a polygon at one side. */
static size_t clip(Seam *seam, const Box *box, int side, int corner[static MOST_CORNERS], size_t count)
{
    int out[MOST_CORNERS + 1];
    size_t made = 0;
    for (size_t i = 0; i < count; i++) {
        int from = corner[i], to = corner[(i + 1) % count];
        bool in = depth(box, side, seam->points.items[from]) >= 0, next = depth(box, side, seam->points.items[to]) >= 0;
        if (in) {
            out[made++] = from;
        }
        if (in != next) {
            int at = crossing(seam, box, side, from, to);
            if (at != from && at != to) {
                out[made++] = at;
            }
        }
    }
    memcpy(corner, out, made * sizeof *corner);
    return made;
}

Level level_cut(const Level *level, const Box *box)
{
    if (!is_box(box)) {
        return *level;
    }
    Seam seam = {0};
    for (size_t i = 0; i < level->point_count; i++) {
        PUSH(&seam.points, level->points[i]);
    }
    struct {
        Walked *items;
        size_t count, room;
    } kept = {0};
    for (size_t i = 0; i < level->triangle_count; i++) {
        int corner[MOST_CORNERS];
        size_t count = 3;
        memcpy(corner, level->triangles[i].corner, sizeof level->triangles[i].corner);
        for (int side = 0; side < SIDES && count >= 3; side++) {
            count = clip(&seam, box, side, corner, count);
        }
        for (size_t k = 2; k < count; k++) {
            const Walked *whole = &level->triangles[i];
            PUSH(&kept, ((Walked){.info = whole->info, .flags = whole->flags, .corner = {corner[0], corner[k - 1], corner[k]}}));
        }
    }
    NEED(kept.count, "no ground lies in the box %g, %g, %g, %g", box->x0, box->z0, box->x1, box->z1);
    Level out = *level;
    out.points = seam.points.items;
    out.point_count = seam.points.count;
    out.triangles = kept.items;
    out.triangle_count = kept.count;
    return out;
}

Placements level_scenery(Library *library, const Level *level, const Box *box)
{
    Placements out = {0};
    for (size_t i = 0; i < level->placements.count; i++) {
        const Placement *place = &level->placements.items[i];
        bool reaches = box_holds(box, place->at);
        if (!reaches) {
            Triangles faces = {0};
            placement_faces(library, place, &faces);
            double low[] = {INFINITY, INFINITY}, high[] = {-INFINITY, -INFINITY};
            for (size_t k = 0; k < 6 * faces.count; k++) {
                double value = faces.items[k / 6].corner[k / 2 % 3].v[k % 2 ? 2 : 0] / TUROK1_METRES;
                low[k % 2] = fmin(low[k % 2], value);
                high[k % 2] = fmax(high[k % 2], value);
            }
            reaches = low[0] < box->x1 && high[0] > box->x0 && low[1] < box->z1 && high[1] > box->z0;
        }
        if (reaches) {
            PUSH(&out, *place);
        }
    }
    return out;
}

/* A batch that scenery shows upright, how much of it, and the picture that its actor picks. */
typedef struct {
    const SceneBatch *batch;
    int variation;
    double area;
} Look;

/* The solid picture with the largest upright area. */
static Look most_seen(Library *library, const Placements *drawn)
{
    struct {
        Look *items;
        size_t count, room;
    } looks = {0};
    for (size_t i = 0; i < drawn->count; i++) {
        const Placement *place = &drawn->items[i];
        const SceneObject *object = library_object(library, place->object, place->pose);
        for (size_t b = 0; b < object->count; b++) {
            const SceneBatch *batch = &object->items[b];
            const SceneTexture *texture = library_texture(library, batch);
            if (!texture || texture->blended || texture->cutout) {
                continue;
            }
            Triangles faces = {0};
            placement_faces(library, &(Placement){.made = &(SceneObject){.items = &object->items[b], .count = 1}, .at = place->at,
                                                  .scale = place->scale, .turns = place->turns, .quat = place->quat}, &faces);
            size_t at = 0;
            while (at < looks.count && (!same_skin(library_texture(library, looks.items[at].batch)->skin, texture->skin) ||
                                        looks.items[at].variation != place->variation)) {
                at++;
            }
            if (at == looks.count) {
                PUSH(&looks, (Look){batch, place->variation, 0});
            }
            for (size_t k = 0; k < faces.count; k++) {
                Vec across = triangle_normal(faces.items[k].corner);
                double size = vec_length(across);
                looks.items[at].area += fabs(across.v[1]) < UPRIGHT * size ? size / 2 : 0;
            }
        }
    }
    Look best = {0};
    for (size_t i = 0; i < looks.count; i++) {
        best = looks.items[i].area > best.area ? looks.items[i] : best;
    }
    NEED(best.batch, "the cut has no wall whose picture could close it");
    return best;
}

/* The heights of the wall on a side, or false when the archive ends before it. */
static bool wall_heights(const Level *whole, const Level *cut, const Box *box, int side, double *low, double *high)
{
    bool open = false;
    double all_low = INFINITY, all_high = -INFINITY;
    *low = INFINITY;
    *high = -INFINITY;
    for (size_t i = 0; i < whole->point_count; i++) {
        open = open || depth(box, side, whole->points[i]) < 0;
    }
    for (size_t i = 0; i < 3 * cut->triangle_count; i++) {
        Vec at = cut->points[cut->triangles[i / 3].corner[i % 3]];
        all_low = fmin(all_low, at.v[1]);
        all_high = fmax(all_high, at.v[1]);
        if (depth(box, side, at) <= VIEW) {
            *low = fmin(*low, at.v[1]);
            *high = fmax(*high, at.v[1]);
        }
    }
    *low = (*low > *high ? all_low : *low) - UNDER;
    *high = (*high < all_low ? all_high : *high) + OVER;
    return open;
}

/* A wall on one side of a box in the look of a batch. Its front looks into the box. */
static SceneObject *wall_of(Library *library, const Look *look, const Box *box, int side, double low, double high)
{
    enum { TEXEL = 32 };
    int along = 2 - axis_of(side);
    double first = along == 0 ? box->x0 : box->z0, last = along == 0 ? box->x1 : box->z1;
    int wide = (int)ceil((last - first) / PANEL), tall = (int)ceil((high - low) / PANEL);
    size_t count = (size_t)(wide + 1) * (size_t)(tall + 1);
    SceneBatch *batch = mem(1, sizeof *batch);
    *batch = *look->batch;
    batch->flags &= ~FLAG_DOUBLE;
    batch->vertices = (N64Vertices){mem(count, sizeof *batch->vertices.items), count};
    batch->points = mem(count, sizeof *batch->points);
    batch->normals = mem(count, sizeof *batch->normals);
    batch->faces = (Faces){0};
    /* A texel has the same size along both axes. */
    batch->scale[0] = batch->scale[1] = (double)library_texture(library, look->batch)->texture.width / (REPEAT * TEXEL);
    for (size_t i = 0; i < count; i++) {
        double way = (last - first) * (double)(i % (size_t)(wide + 1)) / wide, up = (high - low) * (double)(i / (size_t)(wide + 1)) / tall;
        Vec at = {{0, low + up, 0}};
        at.v[axis_of(side)] = limit_of(box, side);
        at.v[along] = first + way;
        batch->points[i] = at;
        batch->normals[i].v[axis_of(side)] = side < 2 ? 1 : -1;
        batch->vertices.items[i].st[0] = (int)whole(way * TEXEL);
        batch->vertices.items[i].st[1] = (int)whole((high - low - up) * TEXEL);
    }
    /* Along and up turn into the box on the sides low z and high x, and out of it on the other two. */
    bool turned = side == 0 || side == 3;
    for (int i = 0; i < wide * tall; i++) {
        int a = i / wide * (wide + 1) + i % wide, b = a + 1, c = a + wide + 1, d = c + 1;
        PUSH(&batch->faces, (turned ? (Face){{a, c, b}} : (Face){{a, b, c}}));
        PUSH(&batch->faces, (turned ? (Face){{b, c, d}} : (Face){{b, d, c}}));
    }
    SceneObject *out = mem(1, sizeof *out);
    *out = (SceneObject){.number = -1 - side, .items = batch, .count = 1, .read = true};
    return out;
}

Triangles level_close(Library *library, const Level *whole, const Level *cut, const Box *box, Placements *drawn)
{
    Triangles out = {0};
    if (!is_box(box)) {
        return out;
    }
    Look look = most_seen(library, drawn);
    for (int side = 0; side < SIDES; side++) {
        double low, high;
        if (!wall_heights(whole, cut, box, side, &low, &high)) {
            continue;
        }
        Placement wall = {.variation = look.variation, .scale = {{1, 1, 1}}, .turns = -1, .quat = NO_TURN,
                          .made = wall_of(library, &look, box, side, low, high)};
        placement_faces(library, &wall, &out);
        PUSH(drawn, wall);
    }
    return out;
}
