/* The water and the acid of a Turok 3 arena.
 *
 * The game keeps its liquids apart from the ground: planes over the ground plan say where one stands, and how high at most. The game that
 * takes the arena asks each floor for the liquid over it instead. So a floor whose corners all lie in the pools takes their surface. A sill
 * that only reaches into a pool stays dry, and so does a part of a floor over which the pools end. */
#include <math.h>

#include "core/number.h"
#include "games/turok3/turok3.h"

static const double STAND = 0.7;   /* a face whose normal rises by more than this is a floor */
static const double SLACK = 0.06;  /* metres that a floor may reach past the edge of its pool */
static const double COVER = 0.02;  /* metres of liquid that lie over a wet floor at least */
static const double TOUCH = 1e-3;  /* metres within which a corner lies on a line */
static const double NEAR = 0.2;    /* metres between the top of a pool and its drawn face at most */
static const double UNDER = 0.7;   /* metres that liquid stands under a roof, more than a step, or the bake takes the roof for a shore */

/* A pool in the space of the level. */
typedef struct {
    double at[3][2]; /* x and z */
    double height, damage;
} Wet;

/* How far a place lies to the left of the way from a to b, in metres. */
static double beside(const double a[static 2], const double b[static 2], double x, double z)
{
    double along[] = {b[0] - a[0], b[1] - a[1]};
    return (along[0] * (z - a[1]) - along[1] * (x - a[0])) / length_of(along, 2);
}

static bool holds(const Wet *wet, Vec at)
{
    bool left = true, right = true;
    for (int k = 0; k < 3; k++) {
        double away = beside(wet->at[k], wet->at[(k + 1) % 3], at.v[0], at.v[2]);
        left = left && away >= -SLACK;
        right = right && away <= SLACK;
    }
    return (left || right) && at.v[1] < wet->height - COVER;
}

/* The pool over a place, or NULL. Where two of them meet, the first one. */
static const Wet *over(const Wet *wets, size_t count, Vec at)
{
    for (size_t i = 0; i < count; i++) {
        if (holds(&wets[i], at)) {
            return &wets[i];
        }
    }
    return nullptr;
}

static Wet *wets_of(const Pools *pools, const Doubles *faces, double metres)
{
    Wet *out = mem(pools->count, sizeof *out);
    for (size_t i = 0; i < pools->count; i++) {
        const Pool *pool = &pools->items[i];
        double top = pool->top * metres, height = top;
        for (size_t k = 0; k < faces->count; k++) {
            height = fabs(faces->items[k] - top) < NEAR ? faces->items[k] : height;
        }
        out[i] = (Wet){.height = rounded(height, 4), .damage = pool->damage};
        for (int k = 0; k < 3; k++) {
            out[i].at[k][0] = pool->x[k] * metres;
            out[i].at[k][1] = -pool->z[k] * metres; /* the z of the level turns over */
        }
    }
    return out;
}

/* Adds the part of a triangle on one side of a line, as triangles. */
static void add_side(Triangles *out, const Triangle *whole, const double away[static 3], double side)
{
    Vec kept[4];
    size_t count = 0;
    for (int i = 0; i < 3; i++) {
        int next = (i + 1) % 3;
        double a = side * away[i], b = side * away[next];
        if (a >= 0) {
            kept[count++] = whole->corner[i];
        }
        if ((a > 0 && b < 0) || (a < 0 && b > 0)) {
            Vec way = vec_minus(whole->corner[next], whole->corner[i]);
            kept[count++] = vec_add(whole->corner[i], vec_scaled(way, a / (a - b)));
        }
    }
    for (size_t i = 1; i + 1 < count; i++) {
        PUSH(out, (Triangle){{kept[0], kept[i], kept[i + 1]}, whole->surface});
    }
}

/* Cuts triangles along the line through two places. */
static Triangles cut_along(const Triangles *whole, const double a[static 2], const double b[static 2])
{
    Triangles out = {0};
    for (size_t i = 0; i < whole->count; i++) {
        const Triangle *t = &whole->items[i];
        double away[3], low = 0, high = 0;
        for (int k = 0; k < 3; k++) {
            away[k] = beside(a, b, t->corner[k].v[0], t->corner[k].v[2]);
            away[k] = fabs(away[k]) < TOUCH ? 0 : away[k];
            low = fmin(low, away[k]);
            high = fmax(high, away[k]);
        }
        if (low < 0 && high > 0) {
            add_side(&out, t, away, 1);
            add_side(&out, t, away, -1);
        } else {
            PUSH(&out, *t);
        }
    }
    return out;
}

static bool one_place(const double a[static 2], const double b[static 2]) { return a[0] == b[0] && a[1] == b[1]; }

/* Cuts a floor along each edge that two pools of different height share. */
static Triangles cut_floor(const Triangle *floor, const Wet *wets, size_t count)
{
    Triangles out = {0};
    PUSH(&out, *floor);
    for (size_t i = 0; i < 3 * count; i++) {
        const Wet *one = &wets[i / 3];
        const double *a = one->at[i % 3], *b = one->at[(i + 1) % 3];
        for (size_t k = i / 3 + 1; k < count; k++) {
            int shared = 0;
            for (int c = 0; c < 3; c++) {
                shared += one_place(wets[k].at[c], a) || one_place(wets[k].at[c], b);
            }
            if (shared == 2 && wets[k].height != one->height) {
                out = cut_along(&out, a, b);
            }
        }
    }
    return out;
}

/* Whether two triangles lie over each other at some place of the ground plan, by their boxes. */
static bool may_overlap(const Triangle *a, const Triangle *b)
{
    for (int k = 0; k < 3; k += 2) {
        double low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY};
        for (int c = 0; c < 6; c++) {
            double at = (c < 3 ? a : b)->corner[c % 3].v[k];
            low[c / 3] = fmin(low[c / 3], at);
            high[c / 3] = fmax(high[c / 3], at);
        }
        if (high[0] <= low[1] + TOUCH || high[1] <= low[0] + TOUCH) {
            return false;
        }
    }
    return true;
}

static bool is_roof(const Triangle *t)
{
    Vec normal = triangle_normal(t->corner);
    return normal.v[1] < -STAND * vec_length(normal);
}

/* Cuts the pieces of a floor along the outline of each roof that hangs into the liquid over it. */
static Triangles cut_under_roofs(Triangles pieces, const Triangles *solid, double height)
{
    for (size_t i = 0; i < solid->count; i++) {
        const Triangle *roof = &solid->items[i];
        const Vec *c = roof->corner;
        if (!is_roof(roof) || fmin(fmin(c[0].v[1], c[1].v[1]), c[2].v[1]) > height) {
            continue;
        }
        Triangles out = {0};
        for (size_t k = 0; k < pieces.count; k++) {
            const Triangle *piece = &pieces.items[k];
            Triangles parts = {0};
            PUSH(&parts, *piece);
            for (int e = 0; e < 3 && may_overlap(piece, roof) && c[0].v[1] > piece->corner[0].v[1]; e++) {
                Vec a = c[e], b = c[(e + 1) % 3];
                parts = cut_along(&parts, (double[]){a.v[0], a.v[2]}, (double[]){b.v[0], b.v[2]});
            }
            for (size_t n = 0; n < parts.count; n++) {
                PUSH(&out, parts.items[n]);
            }
        }
        pieces = out;
    }
    return pieces;
}

/* Whether no other pool has the edge from a to b, so the liquid ends there. */
static bool is_outline(const Wet *wets, size_t count, size_t pool, const double a[static 2], const double b[static 2])
{
    for (size_t i = 0; i < count; i++) {
        int shared = 0;
        for (int c = 0; i != pool && c < 3; c++) {
            shared += one_place(wets[i].at[c], a) || one_place(wets[i].at[c], b);
        }
        if (shared == 2) {
            return false;
        }
    }
    return true;
}

/* Cuts a piece of a floor along each edge of the outline of the liquid that reaches into it. */
static Triangles cut_at_outline(const Triangle *piece, const Wet *wets, size_t count)
{
    Triangles out = {0};
    PUSH(&out, *piece);
    for (size_t i = 0; i < 3 * count; i++) {
        const double *a = wets[i / 3].at[i % 3], *b = wets[i / 3].at[(i + 1) % 3];
        Triangle edge = {{{{a[0], 0, a[1]}}, {{b[0], 0, b[1]}}, {{a[0], 0, a[1]}}}, SURFACE_GROUND};
        if (may_overlap(piece, &edge) && is_outline(wets, count, i / 3, a, b)) {
            out = cut_along(&out, a, b);
        }
    }
    return out;
}

static Vec middle_of(const Triangle *t) { return vec_scaled(vec_add(vec_add(t->corner[0], t->corner[1]), t->corner[2]), 1 / 3.0); }

/* A liquid in a tunnel fills it up to the roof. The height of its pool lies over the roof, where the bake would find a lake in the void. */
static double under_roof(const Triangles *solid, Vec floor, double height)
{
    for (size_t i = 0; i < solid->count; i++) {
        double roof;
        if (is_roof(&solid->items[i]) && triangle_over(solid->items[i].corner, floor.v[0], floor.v[2], 1e-4, &roof) &&
            roof > floor.v[1] + COVER) {
            height = fmin(height, roof - UNDER);
        }
    }
    return rounded(height, 4);
}

/* The number of the surface of a liquid, which is added when it is new. */
static int surface_of(Json *surfaces, const Wet *wet)
{
    for (size_t i = 0; i < surfaces->count; i++) {
        const Json *height = json_find(surfaces->items[i], "water_y"), *damage = json_find(surfaces->items[i], "damage");
        if (height && json_number(height) == wet->height && (damage ? json_number(damage) : 0) == wet->damage) {
            return (int)i;
        }
    }
    Json *row = JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(wet->height)});
    if (wet->damage > 0) {
        json_set(row, "damage", json_float(wet->damage));
    }
    json_push(surfaces, row);
    return (int)surfaces->count - 1;
}

/* Adds a piece of a floor with the surface of the liquid over its middle. A piece under none stays as it is. */
static void add_marked(Triangles *out, Triangle piece, const Wet *wets, size_t count, const Triangles *solid, Json *surfaces)
{
    Vec middle = middle_of(&piece);
    const Wet *wet = over(wets, count, middle);
    if (wet) {
        Wet capped = *wet;
        capped.height = under_roof(solid, middle, wet->height);
        piece.surface = surface_of(surfaces, &capped);
    }
    PUSH(out, piece);
}

/* Adds a piece of a floor. Where the liquid ends within it, its dry part is cut off, else it stays whole. */
static void add_piece(Triangles *out, const Triangle *piece, const Wet *wets, size_t count, const Triangles *solid, Json *surfaces)
{
    Triangles parts = cut_at_outline(piece, wets, count);
    bool dry = false;
    for (size_t i = 0; i < parts.count; i++) {
        dry = dry || !over(wets, count, middle_of(&parts.items[i]));
    }
    if (!dry) {
        add_marked(out, *piece, wets, count, solid, surfaces);
        return;
    }
    for (size_t i = 0; i < parts.count; i++) {
        add_marked(out, parts.items[i], wets, count, solid, surfaces);
    }
}

void liquid_mark(Triangles *solid, const Pools *pools, const Doubles *faces, double metres, Json *surfaces)
{
    const Wet *wets = wets_of(pools, faces, metres);
    Triangles out = {0};
    for (size_t i = 0; i < solid->count; i++) {
        const Triangle *t = &solid->items[i];
        Vec normal = triangle_normal(t->corner);
        bool under = pools->count && t->surface == SURFACE_GROUND && normal.v[1] > STAND * vec_length(normal);
        for (int k = 0; k < 3; k++) {
            under = under && over(wets, pools->count, t->corner[k]);
        }
        if (!under) {
            PUSH(&out, *t);
            continue;
        }
        double highest = 0;
        for (int k = 0; k < 3; k++) {
            double height = over(wets, pools->count, t->corner[k])->height;
            highest = k ? fmax(highest, height) : height;
        }
        Triangles pieces = cut_under_roofs(cut_floor(t, wets, pools->count), solid, highest);
        for (size_t k = 0; k < pieces.count; k++) {
            add_piece(&out, &pieces.items[k], wets, pools->count, solid, surfaces);
        }
    }
    *solid = out;
}
