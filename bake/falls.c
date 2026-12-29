/* Where a fighter can fall and never come back. Every such landing place needs a kill box, or the bake refuses.
 *
 * From each polygon that a start reaches, the check steps off each open edge until a wall stands in the way at knee height or the floor
 * drops further than a step. An edge with nothing beyond it is a wall. The first floor below is where the fighter lands. It is a trap when
 * no polygon there has a way back to a start. A lift deck counts as floor at both stops. */
#include <math.h>

#include "bake.h"
#include "core/number.h"
#include "core/seeds.h"
#include "core/sight.h"

static const double CELL = 2, STEP = 0.2; /* metres: the side of a square of the lookup grid, and one step past an edge */
static const double WALK_BACK = 6;        /* metres that the check walks from a landing to find floor with a way back */
static const double NOWHERE = -INFINITY;

/* The triangles of each square of the ground plan. */
typedef struct {
    int low_x, low_z, wide, deep;
    Triangles *cells;
} Grid;

static int cell_of(double at) { return (int)floor(at / CELL); }

static Grid grid_of(const Triangles *triangles, bool floors)
{
    Grid out = {0};
    double low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY};
    for (size_t i = 0; i < 6 * triangles->count; i++) {
        double at = triangles->items[i / 6].corner[i / 2 % 3].v[i % 2 ? 2 : 0];
        low[i % 2] = fmin(low[i % 2], at);
        high[i % 2] = fmax(high[i % 2], at);
    }
    if (!triangles->count) {
        return out;
    }
    out = (Grid){cell_of(low[0]), cell_of(low[1]), cell_of(high[0]) - cell_of(low[0]) + 1, cell_of(high[1]) - cell_of(low[1]) + 1,
                 nullptr};
    out.cells = mem((size_t)out.wide * (size_t)out.deep, sizeof *out.cells);
    for (size_t i = 0; i < triangles->count; i++) {
        const Triangle *t = &triangles->items[i];
        if ((t->surface != 0) != floors) {
            continue;
        }
        const Vec *c = t->corner;
        int x0 = cell_of(fmin(fmin(c[0].v[0], c[1].v[0]), c[2].v[0])), x1 = cell_of(fmax(fmax(c[0].v[0], c[1].v[0]), c[2].v[0]));
        int z0 = cell_of(fmin(fmin(c[0].v[2], c[1].v[2]), c[2].v[2])), z1 = cell_of(fmax(fmax(c[0].v[2], c[1].v[2]), c[2].v[2]));
        for (int x = x0; x <= x1; x++) {
            for (int z = z0; z <= z1; z++) {
                PUSH(&out.cells[(z - out.low_z) * out.wide + x - out.low_x], *t);
            }
        }
    }
    return out;
}

static const Triangles *cell_at(const Grid *grid, double x, double z)
{
    static const Triangles none;
    int column = cell_of(x) - grid->low_x, row = cell_of(z) - grid->low_z;
    return column >= 0 && column < grid->wide && row >= 0 && row < grid->deep ? &grid->cells[row * grid->wide + column] : &none;
}

/* The highest floor at or below a height, or NOWHERE. */
static double floor_under(const Grid *floors, double x, double z, double top)
{
    const Triangles *near = cell_at(floors, x, z);
    double out = NOWHERE, height;
    for (size_t i = 0; i < near->count; i++) {
        if (triangle_over(near->items[i].corner, x, z, 0.01, &height) && height <= top) {
            out = fmax(out, height);
        }
    }
    return out;
}

static bool wall_between(const Grid *walls, Vec a, Vec b)
{
    const Triangles *first = cell_at(walls, a.v[0], a.v[2]), *second = cell_at(walls, b.v[0], b.v[2]);
    return sight_blocked(first, a, b) || (second != first && sight_blocked(second, a, b));
}

/* What the check knows of the arena. */
typedef struct {
    const NavMesh *mesh;
    const BakeSettings *settings;
    Grid floors, walls, decks;
    const Triangles *solid; /* all that is no floor */
} Arena;

/* Whether the floor goes on at this height within his reach ahead, a crack that no body falls into. */
static bool bridged(const Arena *arena, double x, double y, double z, const double away[static 2])
{
    double climb = arena->settings->climb;
    for (int n = 1; n <= (int)(arena->settings->reach / STEP); n++) {
        double px = x + n * STEP * away[0], pz = z + n * STEP * away[1];
        if (y - floor_under(&arena->floors, px, pz, y + climb) <= climb || y - floor_under(&arena->decks, px, pz, y + climb) <= climb) {
            return true;
        }
    }
    return false;
}

typedef struct {
    Vec *items;
    size_t count, room;
} Places;

/* Adds where a fighter lands who falls off a floor at height y, from the first place past its edge on. A wall below pushes his body his
 * reach away, so what lies nearer to it catches nobody. A lift deck is no landing. */
static void fall_down(const Arena *arena, Vec at, const double away[static 2], int steps, Places *out)
{
    const BakeSettings *s = arena->settings;
    double x = at.v[0], y = at.v[1], z = at.v[2], over = y + s->climb + 0.1;
    for (int n = 0; n < steps; n++) {
        double floor = floor_under(&arena->floors, x, z, y + s->climb), deck = floor_under(&arena->decks, x, z, y + s->climb);
        double ground = fmax(floor, deck), knee = ground + s->climb + 0.1;
        if (ground == NOWHERE || y - ground <= s->climb) {
            return;
        }
        /* The floor below gives a little past its edge, so the first place may lie in the wall. The look starts a step before it. */
        Vec front = {{x + STEP * away[0], knee, z + STEP * away[1]}};
        if (!wall_between(&arena->walls, front, (Vec){{x - s->reach * away[0], knee, z - s->reach * away[1]}})) {
            if (ground != deck) {
                PUSH(out, (Vec){{x, ground, z}});
            }
            return;
        }
        x += STEP * away[0];
        z += STEP * away[1];
        if (wall_between(&arena->walls, (Vec){{x, over, z}}, (Vec){{x + s->reach * away[0], over, z + s->reach * away[1]}})) {
            return;
        }
    }
}

/* Steps off an edge from a place on it. Adds where a fighter lands. */
static void step_off(const Arena *arena, Vec from, const double away[static 2], Places *out)
{
    const BakeSettings *s = arena->settings;
    double x = from.v[0], y = from.v[1], z = from.v[2];
    int steps = (int)((s->radius + s->reach + 0.6) / STEP);
    for (int n = 0; n < steps; n++) {
        Vec last = {{x, y + s->climb + 0.1, z}};
        x += STEP * away[0];
        z += STEP * away[1];
        /* The centre of a fighter stays his reach off a wall, so a narrower gap takes nobody. */
        Vec body = {{x + s->reach * away[0], last.v[1], z + s->reach * away[1]}};
        if (wall_between(&arena->walls, last, body)) {
            return;
        }
        double floor = floor_under(&arena->floors, x, z, y + s->climb), deck = floor_under(&arena->decks, x, z, y + s->climb);
        double ground = fmax(floor, deck);
        if (ground == NOWHERE) {
            return;
        }
        if (y - ground <= s->climb) {
            y = ground;
        } else if (!bridged(arena, x, y, z, away)) {
            fall_down(arena, (Vec){{x, y, z}}, away, steps, out);
            return;
        }
    }
}

/* Where a fighter lands who steps off an open edge of the marked polygons. */
static Places landings(const Arena *arena, const uint8_t *marked)
{
    Places out = {0};
    for (size_t i = 0; i < arena->mesh->poly_count; i++) {
        const NavPoly *poly = &arena->mesh->polys[i];
        double centre[2] = {0};
        for (size_t k = 0; k < poly->count; k++) {
            centre[0] += poly->verts[k].v[0] / (double)poly->count;
            centre[1] += poly->verts[k].v[2] / (double)poly->count;
        }
        for (size_t k = 0; marked[i] && k < poly->count; k++) {
            const double *a = poly->verts[k].v, *b = poly->verts[(k + 1) % poly->count].v;
            double length = length_of((double[]){b[0] - a[0], b[2] - a[2]}, 2);
            if (poly->neighbours[k] >= 0 || length < STEP) {
                continue;
            }
            double away[2] = {(b[2] - a[2]) / length, (a[0] - b[0]) / length};
            if ((centre[0] - a[0]) * away[0] + (centre[1] - a[2]) * away[1] > 0) {
                away[0] = -away[0];
                away[1] = -away[1];
            }
            for (int part = 1; part <= 3; part++) {
                double share = part / 4.0;
                Vec from = {{a[0] + share * (b[0] - a[0]), a[1] + share * (b[1] - a[1]), a[2] + share * (b[2] - a[2])}};
                const size_t before = out.count;
                step_off(arena, from, away, &out);
                /* A swimmer who comes under a lower surface of the same water swims back. */
                if (poly->area == NAV_SWIM && out.count > before &&
                    bake_dive_opens(from, out.items[before], arena->solid, arena->settings->height)) {
                    out.count = before;
                }
            }
        }
    }
    return out;
}

/* Whether the fighter walks from a landing to a polygon with a way back: over collision floor, past no wall, until that polygon is as near
 * as his reach. The navmesh keeps off every wall and ledge, so a landing is often just beside it. */
static bool returns(const Arena *arena, Vec place, const uint8_t *good)
{
    enum { REACH = 30, SIDE = 2 * REACH + 1 }; /* steps */
    static const int ways[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    const BakeSettings *s = arena->settings;
    uint8_t *seen = mem(SIDE, SIDE);
    struct {
        struct {
            Vec at;
            int column, row;
        } *items;
        size_t count, room;
    } stack = {0};
    PUSH(&stack, (typeof(*stack.items)){place, REACH, REACH});
    seen[REACH * SIDE + REACH] = 1;
    while (stack.count) {
        typeof(*stack.items) here = stack.items[--stack.count];
        const double *at = here.at.v;
        for (size_t i = 0; i < arena->mesh->poly_count; i++) {
            Vec near;
            if (good[i] && nav_nearest(&arena->mesh->polys[i], here.at, &near) <= s->reach + STEP && fabs(near.v[1] - at[1]) <= s->climb + 2 * s->cell_height) {
                return true;
            }
        }
        for (int w = 0; w < 4; w++) {
            int column = here.column + ways[w][0], row = here.row + ways[w][1];
            double far = length_of((double[]){column - REACH, row - REACH}, 2) * STEP;
            if (column < 0 || column >= SIDE || row < 0 || row >= SIDE || far > WALK_BACK || seen[row * SIDE + column]) {
                continue;
            }
            double x = at[0] + STEP * ways[w][0], z = at[2] + STEP * ways[w][1], knee = at[1] + s->climb + 0.1;
            double ground = floor_under(&arena->floors, x, z, at[1] + s->climb);
            if (ground == NOWHERE || wall_between(&arena->walls, (Vec){{at[0], knee, at[2]}}, (Vec){{x, knee, z}})) {
                continue;
            }
            seen[row * SIDE + column] = 1;
            PUSH(&stack, (typeof(*stack.items)){{{x, ground, z}}, column, row});
        }
    }
    return false;
}

typedef struct {
    double low[3], high[3];
} KillBox;

/* Whether a box and an upright prism over a convex outline share room. */
static bool overlaps(const KillBox *box, const Vec *ground, size_t count, double bottom, double top)
{
    if (bottom >= box->high[1] || top <= box->low[1]) {
        return false;
    }
    for (size_t i = 0; i < count + 2; i++) {
        Vec a = ground[i % count], b = ground[(i + 1) % count];
        double x = i < count ? b.v[2] - a.v[2] : i == count, z = i < count ? a.v[0] - b.v[0] : i > count;
        double low = INFINITY, high = -INFINITY, box_low = INFINITY, box_high = -INFINITY;
        for (size_t k = 0; k < count; k++) {
            double at = x * ground[k].v[0] + z * ground[k].v[2];
            low = fmin(low, at);
            high = fmax(high, at);
        }
        for (int k = 0; k < 4; k++) {
            double at = x * (k & 1 ? box->high[0] : box->low[0]) + z * (k & 2 ? box->high[2] : box->low[2]);
            box_low = fmin(box_low, at);
            box_high = fmax(box_high, at);
        }
        if (high <= box_low || box_high <= low) {
            return false;
        }
    }
    return true;
}

/* Whether a box touches a fighter who stands at a place. */
static bool touches(const KillBox *box, Vec at, const BakeSettings *s)
{
    double x = at.v[0], z = at.v[2], r = s->radius;
    const Vec outline[] = {{{x - r, 0, z - r}}, {{x + r, 0, z - r}}, {{x + r, 0, z + r}}, {{x - r, 0, z + r}}};
    return overlaps(box, outline, 4, at.v[1], at.v[1] + s->height);
}

static KillBox *read_boxes(const Json *kill)
{
    KillBox *out = mem(kill->count, sizeof *out);
    for (size_t i = 0; i < kill->count; i++) {
        json_numbers(json_get(kill->items[i], "low"), out[i].low, 3);
        json_numbers(json_get(kill->items[i], "high"), out[i].high, 3);
    }
    return out;
}

/* Whether a box touches a fighter on the way of a link. A drop goes out over the edge, then down. */
static bool on_way(const KillBox *box, const NavLink *link, const BakeSettings *s)
{
    Vec turn = link->kind == NAV_DROP ? (Vec){{link->end.v[0], link->start.v[1], link->end.v[2]}} : link->end;
    const Vec way[] = {link->start, turn, link->end};
    for (int leg = 0; leg < 2; leg++) {
        int steps = (int)(vec_apart(way[leg], way[leg + 1]) / STEP) + 1;
        for (int n = 0; n <= steps; n++) {
            if (touches(box, vec_add(way[leg], vec_scaled(vec_minus(way[leg + 1], way[leg]), (double)n / steps)), s)) {
                return true;
            }
        }
    }
    return false;
}

NavLinks bake_safe_links(const NavLinks *links, const Json *kill, const BakeSettings *settings)
{
    const KillBox *boxes = read_boxes(kill);
    NavLinks out = {0};
    for (size_t i = 0; i < links->count; i++) {
        bool deadly = false;
        for (size_t k = 0; links->items[i].kind == NAV_DROP && k < kill->count; k++) {
            deadly = deadly || on_way(&boxes[k], &links->items[i], settings);
        }
        if (!deadly) {
            PUSH(&out, links->items[i]);
        }
    }
    return out;
}

/* A box may touch no polygon with a way back, no start, item or waypoint, no way of a lift deck and no path of a link that leaves a normal
 * polygon. */
static void check_box(const Arena *arena, const KillBox *box, const uint8_t *normal, const Json *const rows[static 3],
                      const BakeLift *lifts, size_t lift_count)
{
    const BakeSettings *s = arena->settings;
    for (size_t i = 0; i < arena->mesh->poly_count; i++) {
        const NavPoly *poly = &arena->mesh->polys[i];
        double low = INFINITY, high = -INFINITY;
        for (size_t k = 0; k < poly->count; k++) {
            low = fmin(low, poly->verts[k].v[1]);
            high = fmax(high, poly->verts[k].v[1]);
        }
        NEED(!normal[i] || !overlaps(box, poly->verts, poly->count, low, high + s->height), "a kill box touches the floor at %g, %g, %g",
             poly->verts[0].v[0], poly->verts[0].v[1], poly->verts[0].v[2]);
    }
    for (int list = 0; list < 3; list++) {
        for (size_t i = 0; i < rows[list]->count; i++) {
            Vec at;
            json_numbers(json_get(rows[list]->items[i], "position"), at.v, 3);
            NEED(!touches(box, at, s), "a kill box touches the start, item or waypoint at %g, %g, %g", at.v[0], at.v[1], at.v[2]);
        }
    }
    for (size_t i = 0; i < lift_count; i++) {
        double low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY};
        for (size_t k = 0; k < 6 * lifts[i].deck.count; k++) {
            double at = lifts[i].deck.items[k / 6].corner[k / 2 % 3].v[k % 2 ? 2 : 0];
            low[k % 2] = fmin(low[k % 2], at);
            high[k % 2] = fmax(high[k % 2], at);
        }
        const Vec shaft[] = {{{low[0], 0, low[1]}}, {{high[0], 0, low[1]}}, {{high[0], 0, high[1]}}, {{low[0], 0, high[1]}}};
        double first = lifts[i].stops[0].v[1], second = lifts[i].stops[1].v[1];
        NEED(!overlaps(box, shaft, 4, fmin(first, second), fmax(first, second) + s->height), "a kill box touches the way of a lift");
    }
    for (size_t i = 0; i < arena->mesh->link_count; i++) {
        const NavLink *link = &arena->mesh->links[i];
        Vec at;
        int poly = nav_snap(arena->mesh, link->start, 0, &at);
        const bool walked = link->kind != NAV_LIFT && link->kind != NAV_TELEPORTER && link->kind != NAV_SPRING;
        if (!walked || poly < 0 || !normal[poly]) {
            continue;
        }
        NEED(!on_way(box, link, s), "a kill box touches the link of kind %d from %g, %g, %g", link->kind, link->start.v[0],
             link->start.v[1], link->start.v[2]);
    }
}

/* The decks of all lifts at both stops, as floor. */
static Triangles standing_decks(const BakeLift *lifts, size_t count, double slope)
{
    Triangles out = {0};
    for (size_t i = 0; i < 2 * count; i++) {
        const BakeLift *lift = &lifts[i / 2];
        double shift = i % 2 ? lift->stops[1].v[1] - lift->stops[0].v[1] : 0;
        for (size_t k = 0; k < lift->deck.count; k++) {
            Triangle t = lift->deck.items[k];
            t.surface = NAV_WALK;
            for (int c = 0; c < 3; c++) {
                t.corner[c].v[1] += shift;
            }
            if (is_floor(t.corner, slope)) {
                PUSH(&out, t);
            }
        }
    }
    return out;
}

size_t bake_check_falls(const NavMesh *mesh, const Triangles *areas, const BakeLift *lifts, size_t lift_count, const Json *spawns,
                        const Json *waypoints, const BakeSettings *settings)
{
    Triangles decks = standing_decks(lifts, lift_count, settings->slope);
    const Triangles solid = bake_walls(areas);
    Arena arena = {mesh, settings, grid_of(areas, true), grid_of(areas, false), grid_of(&decks, true), &solid};
    const Json *starts = json_get(spawns, "starts"), *kill = json_get(spawns, "kill");
    const uint8_t *steps = nav_steps(mesh);
    uint8_t *good = mem(mesh->poly_count, 1), *there = mem(mesh->poly_count, 1), *normal = mem(mesh->poly_count, 1);
    for (size_t i = 0; i < starts->count; i++) {
        Vec at, on;
        json_numbers(json_get(starts->items[i], "position"), at.v, 3);
        int poly = nav_snap(mesh, at, 0, &on);
        NEED(poly >= 0, "a start stands on no polygon");
        good[poly] = there[poly] = 1;
    }
    nav_reach(steps, mesh->poly_count, good, true);
    nav_reach(steps, mesh->poly_count, there, false);
    for (size_t i = 0; i < mesh->poly_count; i++) {
        normal[i] = good[i] && there[i];
    }
    for (size_t i = 0; i < mesh->link_count; i++) {
        const NavLink *link = &mesh->links[i];
        const double *at = link->end.v;
        Vec on;
        const bool pad = link->kind == NAV_TELEPORTER || link->kind == NAV_SPRING;
        const int poly = pad ? nav_snap(mesh, link->end, 0, &on) : -1;
        NEED(!pad || (poly >= 0 && good[poly]), "a pad leads to %g, %g, %g, and no way leads back from there", at[0], at[1], at[2]);
    }
    const KillBox *boxes = read_boxes(kill);
    const Json *const rows[] = {starts, json_get(spawns, "items"), json_get(waypoints, "points")};
    for (size_t i = 0; i < kill->count; i++) {
        check_box(&arena, &boxes[i], normal, rows, lifts, lift_count);
    }
    Places all = landings(&arena, there);
    size_t covered = 0;
    for (size_t i = 0; i < all.count; i++) {
        const double *at = all.items[i].v;
        bool inside = false;
        for (size_t k = 0; k < kill->count; k++) {
            const KillBox *box = &boxes[k];
            inside = inside || (box->low[0] <= at[0] && at[0] <= box->high[0] && box->low[1] <= at[1] && at[1] <= box->high[1] &&
                                box->low[2] <= at[2] && at[2] <= box->high[2]);
        }
        covered += inside;
        NEED(inside || returns(&arena, all.items[i], good),
             "a fighter can fall to %g, %g, %g and never come back, and no kill box covers it", at[0], at[1], at[2]);
    }
    return covered;
}
