/* What goes into Recast, made from the collision file and the surfaces of a level, and the links between its parts. */
#include <math.h>
#include <stdlib.h>

#include "bake.h"
#include "core/number.h"
#include "core/seeds.h"
#include "core/sight.h"

static const double SPACING = 4; /* metres between two links of one kind that join the same parts */
static const double PIECE = 2;   /* metres of an open edge that hold one end of a link */
static const double LIP = 1.1;   /* of the reach: a body whose middle is this far past an edge is not held by it */
static const double SLIM = 0.8;  /* of the radius or the reach: the floor of the navmesh may lie this near, by the size of its cells */
enum { MOST_CORNERS = 6 };

typedef struct {
    Vec corner[MOST_CORNERS];
    size_t count;
} Polygon;

/* The part of a polygon under or over a height. */
static Polygon clip(const Polygon *whole, double height, bool below)
{
    Polygon out = {0};
    for (size_t i = 0; i < whole->count; i++) {
        Vec a = whole->corner[i], b = whole->corner[(i + 1) % whole->count];
        bool inside_a = (a.v[1] <= height) == below, inside_b = (b.v[1] <= height) == below;
        if (inside_a) {
            out.corner[out.count++] = a;
        }
        if (inside_a != inside_b) {
            double t = (height - a.v[1]) / (b.v[1] - a.v[1]);
            out.corner[out.count++] = (Vec){{a.v[0] + t * (b.v[0] - a.v[0]), height, a.v[2] + t * (b.v[2] - a.v[2])}};
        }
    }
    return out;
}

static void add_fan(Triangles *out, const Polygon *polygon, int area)
{
    for (size_t i = 1; i + 1 < polygon->count; i++) {
        PUSH(out, (Triangle){{polygon->corner[0], polygon->corner[i], polygon->corner[i + 1]}, area});
    }
}

Triangles bake_areas(const Soup *soup, const uint8_t *only, const Json *surfaces, const BakeSettings *settings)
{
    Triangles all = soup_triangles(soup), out = {0};
    for (size_t i = 0; i < all.count; i++) {
        Triangle t = all.items[i];
        if (only && !only[i]) {
            continue;
        }
        NEED((size_t)t.surface < surfaces->count, "a triangle names a surface that the level does not hold");
        const Json *water = json_find(surfaces->items[t.surface], "water_y");
        bool floor = is_floor(t.corner, settings->slope);
        t.surface = floor ? NAV_WALK : 0;
        if (!water) {
            PUSH(&out, t);
            continue;
        }
        double height = json_number(water), line = height - settings->swim_depth;
        NEED(!floor || height > fmin(fmin(t.corner[0].v[1], t.corner[1].v[1]), t.corner[2].v[1]),
             "a wet floor triangle at %g, %g, %g has no water above it", t.corner[0].v[0], t.corner[0].v[1], t.corner[0].v[2]);
        Polygon whole = {.corner = {t.corner[0], t.corner[1], t.corner[2]}, .count = 3};
        Polygon deep = clip(&whole, line, true);
        if (floor) {
            Polygon shallow = clip(&whole, line, false);
            add_fan(&out, &shallow, NAV_WALK);
            add_fan(&out, &deep, 0);
        } else {
            PUSH(&out, t);
        }
        for (size_t k = 0; k < deep.count; k++) {
            deep.corner[k].v[1] = height;
        }
        add_fan(&out, &deep, NAV_SWIM);
    }
    return out;
}

Triangles bake_walls(const Triangles *areas)
{
    Triangles out = {0};
    for (size_t i = 0; i < areas->count; i++) {
        if (!areas->items[i].surface) {
            PUSH(&out, areas->items[i]);
        }
    }
    return out;
}

bool bake_dive_opens(Vec high, Vec low, const Triangles *walls, double body)
{
    double floor = -INFINITY;
    for (int end = 0; end < 2; end++) {
        Vec at = end ? low : high;
        double under = -INFINITY, height;
        for (size_t i = 0; i < walls->count; i++) {
            if (triangle_over(walls->items[i].corner, at.v[0], at.v[2], 0.01, &height) && height < low.v[1] - 0.01) {
                under = fmax(under, height);
            }
        }
        if (under == -INFINITY) {
            return false;
        }
        floor = fmax(floor, under);
    }
    double middle = (low.v[1] + floor) / 2;
    return low.v[1] - floor >= body &&
           !sight_blocked(walls, (Vec){{high.v[0], middle, high.v[2]}}, (Vec){{low.v[0], middle, low.v[2]}});
}

static double sideways(Vec a, Vec b) { return length_of((double[]){a.v[0] - b.v[0], a.v[2] - b.v[2]}, 2); }

/* Twice the area of a triangle seen from above, over zero when it turns left. */
static double turn_of(Vec a, Vec b, Vec c)
{
    return (b.v[0] - a.v[0]) * (c.v[2] - a.v[2]) - (b.v[2] - a.v[2]) * (c.v[0] - a.v[0]);
}

static int by_ground_plan(const void *a, const void *b)
{
    const double *x = ((const Vec *)a)->v, *y = ((const Vec *)b)->v;
    return x[0] != y[0] ? (x[0] < y[0] ? -1 : 1) : x[2] != y[2] ? (x[2] < y[2] ? -1 : 1) : 0;
}

LiftColumn bake_lift_column(const BakeLift *lift, const BakeSettings *settings)
{
    enum { SIDES = 8 };
    const Vec way = vec_minus(lift->stops[1], lift->stops[0]);
    const double around = SLIM * settings->radius / cos(M_PI / SIDES);
    size_t count = 0, corners = 0;
    Vec *points = mem(6 * SIDES * lift->deck.count, sizeof *points), *hull = mem(12 * SIDES * lift->deck.count + 1, sizeof *hull);
    for (size_t i = 0; i < 3 * lift->deck.count; i++) {
        const Vec at = lift->deck.items[i / 3].corner[i % 3];
        for (int k = 0; k < 2 * SIDES; k++) {
            const double angle = (k % SIDES + 0.5) * 2 * M_PI / SIDES;
            const Vec stop = k < SIDES ? at : vec_add(at, way);
            points[count++] = (Vec){{stop.v[0] + around * cos(angle), 0, stop.v[2] + around * sin(angle)}};
        }
    }
    NEED(count, "a lift has no deck");
    qsort(points, count, sizeof *points, by_ground_plan);
    /* The lower half of the outline from left to right, then the upper half back. */
    for (int half = 0; half < 2; half++) {
        const size_t first = corners;
        for (size_t i = 0; i < count; i++) {
            const Vec at = points[half ? count - 1 - i : i];
            while (corners >= first + 2 && turn_of(hull[corners - 2], hull[corners - 1], at) <= 1e-6) {
                corners--;
            }
            hull[corners++] = at;
        }
        corners--; /* the other half begins with it */
    }
    LiftColumn out = {.count = corners};
    NEED(corners >= 3 && corners <= COLUMN_CORNERS, "the deck of a lift has an outline of %zu corners", corners);
    memcpy(out.corner, hull, corners * sizeof *hull);
    return out;
}

static bool in_column(const LiftColumn *column, Vec at)
{
    for (size_t i = 0; i < column->count; i++) {
        if (turn_of(column->corner[i], column->corner[(i + 1) % column->count], at) <= 0) {
            return false;
        }
    }
    return true;
}

/* For each polygon the number of its part, joined over shared edges. */
static int *parts_of(const NavMesh *mesh)
{
    int *out = mem(mesh->poly_count, sizeof *out);
    memset(out, -1, mesh->poly_count * sizeof *out);
    for (size_t seed = 0; seed < mesh->poly_count; seed++) {
        Ints stack = {0};
        if (out[seed] < 0) {
            PUSH(&stack, (int)seed);
        }
        while (stack.count) {
            const NavPoly *poly = &mesh->polys[stack.items[--stack.count]];
            out[poly - mesh->polys] = (int)seed;
            for (size_t k = 0; k < poly->count; k++) {
                if (poly->neighbours[k] >= 0 && out[poly->neighbours[k]] < 0) {
                    PUSH(&stack, poly->neighbours[k]);
                }
            }
        }
    }
    return out;
}

/* The end of a lift link at one stop: the floor of one part outside of the column that lies nearest to the stop. A polygon that goes on under
 * the deck has it on the outline of the column. False when the part has no floor there. */
static bool lift_end(const NavMesh *mesh, const int *parts, int part, const LiftColumn *column, Vec stop, double reach,
                     const Triangles *walls, const BakeSettings *settings, Vec *out)
{
    enum { PLACES = 64 }; /* on each side of the outline */
    double best = INFINITY;
    for (size_t i = 0; i < mesh->poly_count; i++) {
        if (parts[i] != part) {
            continue;
        }
        Vec at;
        double away = nav_nearest(&mesh->polys[i], stop, &at);
        const bool under = in_column(column, at);
        if (away > reach || away >= best) {
            continue;
        }
        for (size_t n = 0; n < (under ? PLACES * column->count : 1); n++) {
            if (under) {
                const Vec a = column->corner[n / PLACES], b = column->corner[(n / PLACES + 1) % column->count];
                const Vec place = vec_add(a, vec_scaled(vec_minus(b, a), (double)(n % PLACES) / PLACES));
                away = nav_nearest(&mesh->polys[i], place, &at) > 0 ? INFINITY : sideways(at, stop);
            }
            /* the way is looked at one metre over deck and floor */
            if (away < best && fabs(at.v[1] - stop.v[1]) <= settings->climb &&
                !sight_blocked(walls, (Vec){{stop.v[0], stop.v[1] + 1, stop.v[2]}}, (Vec){{at.v[0], at.v[1] + 1, at.v[2]}})) {
                best = away;
                *out = at;
            }
        }
    }
    return best < INFINITY;
}

NavLinks bake_lift_links(const NavMesh *mesh, const BakeLift *lift, const Triangles *walls, const BakeSettings *settings)
{
    const int *parts = parts_of(mesh);
    const LiftColumn column = bake_lift_column(lift, settings);
    double reach = 0;
    for (size_t i = 0; i < 3 * lift->deck.count; i++) {
        reach = fmax(reach, sideways(lift->deck.items[i / 3].corner[i % 3], lift->stops[0]));
    }
    reach += 2 * settings->reach;
    struct {
        Vec *items;
        size_t count, room;
    } ends[2] = {0};
    for (size_t stop = 0; stop < 2; stop++) {
        for (size_t i = 0; i < mesh->poly_count; i++) {
            Vec at;
            /* a part has the number of its first polygon */
            if (parts[i] == (int)i && lift_end(mesh, parts, (int)i, &column, lift->stops[stop], reach, walls, settings, &at)) {
                PUSH(&ends[stop], at);
            }
        }
        const double *at = lift->stops[stop].v;
        NEED(ends[stop].count, "a lift has no floor beside its deck at the stop %g, %g, %g", at[0], at[1], at[2]);
    }
    NavLinks out = {0};
    for (size_t i = 0; i < ends[0].count * ends[1].count; i++) {
        PUSH(&out, (NavLink){ends[0].items[i / ends[1].count], ends[1].items[i % ends[1].count], NAV_LIFT, !lift->ridden});
    }
    return out;
}

bool bake_in_shaft(const NavLink *link, const BakeLift *lifts, size_t lift_count, const BakeSettings *settings)
{
    bool inside = false;
    for (size_t k = 0; k < lift_count && (link->kind == NAV_DROP || link->kind == NAV_JUMP); k++) {
        const LiftColumn column = bake_lift_column(&lifts[k], settings);
        const double first = lifts[k].stops[0].v[1], second = lifts[k].stops[1].v[1];
        const bool over = link->end.v[1] > fmax(first, second) + settings->climb, under = link->start.v[1] < fmin(first, second) - settings->climb;
        inside = inside || (!over && !under && in_column(&column, link->end));
    }
    return inside;
}

NavLinks bake_needed_links(const NavMesh *mesh, const NavLinks *shaft)
{
    NavLinks ways = {0}, out = {0};
    for (size_t i = 0; i < mesh->link_count; i++) {
        PUSH(&ways, mesh->links[i]);
    }
    for (size_t i = 0; i < shaft->count; i++) {
        const NavLink *link = &shaft->items[i];
        NavMesh now = *mesh;
        now.links = ways.items;
        now.link_count = ways.count;
        Vec at;
        const int from = nav_snap(mesh, link->start, 0, &at), to = nav_snap(mesh, link->end, 0, &at);
        NEED(from >= 0 && to >= 0, "a drop into a lift shaft ends on no polygon");
        uint8_t *found = mem(mesh->poly_count, 1);
        found[from] = 1;
        nav_reach(nav_steps(&now), mesh->poly_count, found, false);
        if (!found[to]) {
            PUSH(&ways, *link);
            PUSH(&out, *link);
        }
    }
    return out;
}

/* A piece of an open edge of a polygon. */
typedef struct {
    Vec ends[2], middle;
    int area, part;
} Edge;

static Vec middle_of(Vec a, Vec b)
{
    return (Vec){{(a.v[0] + b.v[0]) / 2, (a.v[1] + b.v[1]) / 2, (a.v[2] + b.v[2]) / 2}};
}

static int by_place(Vec a, Vec b)
{
    for (int k = 0; k < 3; k++) {
        if (a.v[k] != b.v[k]) {
            return a.v[k] < b.v[k] ? -1 : 1;
        }
    }
    return 0;
}

/* The nearest places of two edges, seen from above, each an end or the middle of its edge or right across from one. The middle has rank 0
 * and wins over an end that is as near, since an end may stand in a corner. */
static int closest(const Edge *first, const Edge *second, Vec out[static 2])
{
    double best = INFINITY;
    int best_rank = 0;
    for (int turned = 0; turned < 2; turned++) {
        const Edge *from = turned ? second : first, *to = turned ? first : second;
        const double *c = to->ends[0].v, *d = to->ends[1].v;
        for (int rank = 0; rank < 3; rank++) {
            Vec end = rank ? from->ends[rank - 1] : from->middle;
            double dx = d[0] - c[0], dz = d[2] - c[2], size = dx * dx + dz * dz;
            double t = fmax(0, fmin(1, ((end.v[0] - c[0]) * dx + (end.v[2] - c[2]) * dz) / (size != 0 ? size : 1)));
            Vec at = {{c[0] + t * dx, c[1] + t * (d[1] - c[1]), c[2] + t * dz}};
            Vec pair[2] = {turned ? at : end, turned ? end : at};
            double away = rounded(sideways(end, at), 2);
            int order = away != best ? (away < best ? -1 : 1) : rank != best_rank ? rank - best_rank : by_place(pair[0], out[0]);
            order = order ? order : by_place(pair[1], out[1]);
            if (order < 0) {
                best = away;
                best_rank = rank;
                memcpy(out, pair, sizeof pair);
            }
        }
    }
    return best_rank;
}

typedef struct {
    double away, rise;
    int rank, kind, from, to; /* from and to are parts */
    Vec start, end;
} Found;

static int by_order(const void *a, const void *b)
{
    const Found *x = a, *y = b;
    if (x->away != y->away) {
        return x->away < y->away ? -1 : 1;
    }
    if (x->rise != y->rise) {
        return x->rise < y->rise ? -1 : 1;
    }
    int order = x->rank != y->rank ? x->rank - y->rank : x->kind != y->kind ? x->kind - y->kind : x->from - y->from;
    order = order ? order : x->to - y->to;
    order = order ? order : by_place(x->start, y->start);
    return order ? order : by_place(x->end, y->end);
}

/* The kind of link between two edges whose higher end is start, or 0 for none. */
static int link_kind(const Edge *a, const Edge *b, bool a_is_high, Vec start, Vec end, const Triangles *walls,
                     const BakeSettings *settings)
{
    double rise = start.v[1] - end.v[1];
    bool wet_a = a->area == NAV_SWIM, wet_b = b->area == NAV_SWIM;
    if (wet_a && wet_b) {
        return a->part != b->part && bake_dive_opens(start, end, walls, settings->height) ? NAV_DIVE : 0;
    }
    if (wet_a || wet_b) {
        bool wet_is_high = wet_a == a_is_high && rise > 0.5;
        return wet_is_high || rise > settings->jump ? 0 : NAV_SHORE;
    }
    if (a->part == b->part || rise > settings->drop) {
        return 0;
    }
    return rise <= settings->jump ? NAV_JUMP : NAV_DROP;
}

/* Whether nothing stands in a body that goes straight from one place to another. low and high are heights over its feet. */
static bool body_passes(const Triangles *solid, Vec from, Vec to, double low, double high, double radius)
{
    enum { SIDES = 8, LINES = 5 };
    for (int side = 0; side <= SIDES; side++) {
        const double angle = side * 2 * M_PI / SIDES, out = side < SIDES ? radius : 0;
        for (int line = 0; line < (high > low ? LINES : 1); line++) {
            const Vec by = {{out * cos(angle), low + (high - low) * line / (LINES - 1), out * sin(angle)}};
            if (sight_blocked(solid, vec_add(from, by), vec_add(to, by))) {
                return false;
            }
        }
    }
    return true;
}

/* Whether a fighter gets along a link: level from its higher end until he is over the lower one, and there down or up. The way over the
 * edge and the shaft beside it both take his body, so no rail, no post, no ceiling and no floor stands in it. */
static bool body_fits(const Triangles *solid, Vec high, Vec low, const BakeSettings *settings)
{
    const double knee = settings->climb + 0.05, radius = SLIM * settings->reach;
    const Vec over = {{low.v[0], high.v[1], low.v[2]}};
    return body_passes(solid, high, over, knee, settings->height, radius) &&
           body_passes(solid, vec_add(low, (Vec){{0, knee, 0}}), vec_add(over, (Vec){{0, settings->height, 0}}), 0, 0, radius);
}

/* Moves the lower end of a link away from the ledge until the body falls clear of it. The floor of the navmesh begins at the reach from
 * the cliff, and there the lip still holds a body at the height of the ledge. False when no floor of the navmesh lies far enough out. */
static bool clear_of_lip(const NavMesh *mesh, const Triangles *solid, Vec high, Vec *low, const BakeSettings *settings)
{
    static const double STEP = 0.1; /* metres */
    enum { STEPS = 6, SIDES = 16 };
    const double away = sideways(high, *low), bottom = low->v[1] + settings->climb + 0.05, top = high.v[1] + settings->climb;
    if (away < STEP) {
        return false;
    }
    const Vec out = {{(low->v[0] - high.v[0]) / away, 0, (low->v[2] - high.v[2]) / away}};
    for (int step = 0; step <= STEPS; step++) {
        const Vec at = vec_add(*low, vec_scaled(out, step * STEP));
        bool held = false;
        for (int side = 0; side < SIDES && !held; side++) {
            const double angle = side * 2 * M_PI / SIDES, x = at.v[0] + LIP * settings->reach * cos(angle);
            const double z = at.v[2] + LIP * settings->reach * sin(angle);
            held = sight_blocked(solid, (Vec){{x, bottom, z}}, (Vec){{x, top, z}});
        }
        for (size_t i = 0; !held && i < mesh->poly_count; i++) {
            Vec floor;
            if (nav_nearest(&mesh->polys[i], at, &floor) == 0 && fabs(floor.v[1] - low->v[1]) <= settings->climb) {
                *low = floor;
                return true;
            }
        }
    }
    return false;
}

/* What stops a body: all but the surface of water. */
static Triangles solid_of(const Triangles *areas)
{
    Triangles out = {0};
    for (size_t i = 0; i < areas->count; i++) {
        if (areas->items[i].surface != NAV_SWIM) {
            PUSH(&out, areas->items[i]);
        }
    }
    return out;
}

NavLinks bake_links(const NavMesh *mesh, const Triangles *areas, const BakeSettings *settings)
{
    const Triangles made = bake_walls(areas), *walls = &made, solid = solid_of(areas);
    const int *parts = parts_of(mesh);
    double reach = settings->radius + settings->reach + 1;
    struct {
        Edge *items;
        size_t count, room;
    } edges = {0};
    struct {
        Found *items;
        size_t count, room;
    } found = {0}, kept = {0};
    for (size_t i = 0; i < mesh->poly_count; i++) {
        const NavPoly *poly = &mesh->polys[i];
        for (size_t k = 0; k < poly->count; k++) {
            Vec a = poly->verts[k], b = poly->verts[(k + 1) % poly->count];
            const Vec along = vec_minus(b, a);
            const int pieces = poly->neighbours[k] < 0 ? (int)fmax(1, ceil(sideways(a, b) / PIECE)) : 0;
            for (int n = 0; n < pieces; n++) {
                const Vec from = vec_add(a, vec_scaled(along, (double)n / pieces)), to = vec_add(a, vec_scaled(along, (n + 1.0) / pieces));
                PUSH(&edges, (Edge){{from, to}, middle_of(from, to), poly->area, parts[i]});
            }
        }
    }
    for (size_t i = 0; i < edges.count; i++) {
        for (size_t k = i + 1; k < edges.count; k++) {
            const Edge *a = &edges.items[i], *b = &edges.items[k];
            Vec ends[2] = {a->middle, b->middle};
            /* A link joins the middles of two pieces, and a dive their nearest places. */
            int rank = a->area == NAV_SWIM && b->area == NAV_SWIM && a->part != b->part ? closest(a, b, ends) : 0;
            double away = sideways(ends[0], ends[1]);
            if (away > reach) {
                continue;
            }
            bool a_is_high = ends[0].v[1] >= ends[1].v[1];
            Vec start = a_is_high ? ends[0] : ends[1], end = a_is_high ? ends[1] : ends[0];
            int kind = link_kind(a, b, a_is_high, start, end, walls, settings);
            if (kind) {
                PUSH(&found, (Found){rounded(away, 6), start.v[1] - end.v[1], rank, kind, a_is_high ? a->part : b->part,
                                     a_is_high ? b->part : a->part, start, end});
            }
        }
    }
    if (found.count) {
        qsort(found.items, found.count, sizeof *found.items, by_order);
    }
    NavLinks out = {0};
    for (size_t i = 0; i < found.count; i++) {
        Found *link = &found.items[i];
        bool near = false;
        for (size_t k = 0; k < kept.count; k++) {
            const Found *other = &kept.items[k];
            near = near || (other->kind == link->kind && other->from == link->from && other->to == link->to &&
                            vec_apart(other->start, link->start) < SPACING);
        }
        const bool lands = link->kind == NAV_DROP || link->kind == NAV_JUMP;
        if (near || (lands && !clear_of_lip(mesh, &solid, link->start, &link->end, settings)) ||
            (link->kind != NAV_DIVE && !body_fits(&solid, link->start, link->end, settings))) { /* a dive is checked already */
            continue;
        }
        PUSH(&kept, *link);
        PUSH(&out, (NavLink){link->start, link->end, link->kind, link->kind != NAV_DROP});
    }
    return out;
}

/* Marks the parts of the mesh that a pad leads to. */
static uint8_t *perches_of(const NavMesh *mesh, const int *parts)
{
    uint8_t *out = mem(mesh->poly_count, 1);
    for (size_t i = 0; i < mesh->link_count; i++) {
        const NavLink *link = &mesh->links[i];
        Vec at;
        const int poly = link->kind == NAV_TELEPORTER || link->kind == NAV_SPRING ? nav_snap(mesh, link->end, 0, &at) : -1;
        if (poly >= 0) {
            out[parts[poly]] = 1;
        }
    }
    return out;
}

/* The highest floor to walk on under a place by more than a jump. */
static bool floor_below(const NavMesh *mesh, Vec at, const BakeSettings *settings, Vec *out)
{
    bool found = false;
    for (size_t i = 0; i < mesh->poly_count; i++) {
        Vec floor;
        if (mesh->polys[i].area != NAV_WALK || nav_nearest(&mesh->polys[i], at, &floor) > 0) {
            continue;
        }
        const double fall = at.v[1] - floor.v[1];
        if (fall > settings->jump && fall <= settings->drop && (!found || floor.v[1] > out->v[1])) {
            *out = floor;
            found = true;
        }
    }
    return found;
}

NavLinks bake_perch_drops(const NavMesh *mesh, const Triangles *areas, const BakeSettings *settings)
{
    const Triangles solid = solid_of(areas);
    const int *parts = parts_of(mesh);
    const uint8_t *perches = perches_of(mesh, parts);
    NavLinks out = {0};
    for (size_t i = 0; i < mesh->poly_count; i++) {
        const NavPoly *poly = &mesh->polys[i];
        for (size_t k = 0; perches[parts[i]] && poly->area == NAV_WALK && k < poly->count; k++) {
            const Vec a = poly->verts[k], b = poly->verts[(k + 1) % poly->count], high = middle_of(a, b);
            const double size = sideways(a, b);
            if (poly->neighbours[k] >= 0 || size == 0) {
                continue;
            }
            /* Across the edge, on the side that the polygon is not on. */
            Vec way = {{(b.v[2] - a.v[2]) / size, 0, (a.v[0] - b.v[0]) / size}}, low;
            const Vec other = poly->verts[(k + 2) % poly->count];
            way = vec_dot(vec_minus(other, high), way) > 0 ? vec_scaled(way, -1) : way;
            const Vec over = vec_add(high, vec_scaled(way, settings->ledge + LIP * settings->reach));
            if (floor_below(mesh, over, settings, &low) && clear_of_lip(mesh, &solid, high, &low, settings) &&
                body_fits(&solid, high, low, settings)) {
                PUSH(&out, (NavLink){high, low, NAV_DROP, false});
            }
        }
    }
    return out;
}
