/* What goes into Recast, made from the collision file and the surfaces of a level, and the links between its parts. */
#include <math.h>
#include <stdlib.h>

#include "bake.h"
#include "core/number.h"
#include "core/seeds.h"
#include "core/sight.h"

static const double SPACING = 4; /* metres between two links of one kind that join the same parts */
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

/* Whether a swimmer gets under water from one surface to a higher one: the opening from the higher of the two floors to the lower surface
 * takes the body, and nothing crosses the line through its middle. */
static bool dive_opens(Vec high, Vec low, const Triangles *walls, double body)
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

NavLink bake_lift_link(const NavMesh *mesh, const BakeLift *lift, const Triangles *walls, const BakeSettings *settings)
{
    double reach = 0;
    Vec ends[2];
    for (size_t i = 0; i < 3 * lift->deck.count; i++) {
        const double *at = lift->deck.items[i / 3].corner[i % 3].v;
        reach = fmax(reach, length_of((double[]){at[0] - lift->stops[0].v[0], at[2] - lift->stops[0].v[2]}, 2));
    }
    reach += 2 * settings->radius;
    for (int end = 0; end < 2; end++) {
        Vec stop = lift->stops[end];
        double best = INFINITY;
        for (size_t i = 0; i < mesh->poly_count; i++) {
            Vec at;
            double away = nav_nearest(&mesh->polys[i], stop, &at);
            /* the way is looked at one metre over deck and floor */
            if (away < best && away <= reach && fabs(at.v[1] - stop.v[1]) <= settings->climb &&
                !sight_blocked(walls, (Vec){{stop.v[0], stop.v[1] + 1, stop.v[2]}}, (Vec){{at.v[0], at.v[1] + 1, at.v[2]}})) {
                best = away;
                ends[end] = at;
            }
        }
        NEED(best < INFINITY, "a lift has no floor beside its deck at the stop %g, %g, %g", stop.v[0], stop.v[1], stop.v[2]);
    }
    return (NavLink){ends[0], ends[1], NAV_LIFT, true};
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

/* An open edge of a polygon. */
typedef struct {
    Vec ends[2], middle;
    int area, part;
} Edge;

static Vec middle_of(Vec a, Vec b)
{
    return (Vec){{(a.v[0] + b.v[0]) / 2, (a.v[1] + b.v[1]) / 2, (a.v[2] + b.v[2]) / 2}};
}

static double sideways(Vec a, Vec b) { return length_of((double[]){a.v[0] - b.v[0], a.v[2] - b.v[2]}, 2); }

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
        return a->part != b->part && dive_opens(start, end, walls, settings->height) ? NAV_DIVE : 0;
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

/* Whether nothing lies between the end of a drop and the height that it starts from. The way over the edge is looked at apart. */
static bool falls_free(const Triangles *areas, Vec start, Vec end)
{
    static const double OVER = 0.5; /* metres over both floors */
    return !sight_blocked(areas, (Vec){{end.v[0], start.v[1] + OVER, end.v[2]}}, (Vec){{end.v[0], end.v[1] + OVER, end.v[2]}});
}

NavLinks bake_links(const NavMesh *mesh, const Triangles *areas, const BakeSettings *settings)
{
    const Triangles made = bake_walls(areas), *walls = &made;
    const int *parts = parts_of(mesh);
    double reach = 2 * settings->radius + 1;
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
            if (poly->neighbours[k] < 0) {
                PUSH(&edges, (Edge){{a, b}, middle_of(a, b), poly->area, parts[i]});
            }
        }
    }
    for (size_t i = 0; i < edges.count; i++) {
        for (size_t k = i + 1; k < edges.count; k++) {
            const Edge *a = &edges.items[i], *b = &edges.items[k];
            Vec ends[2] = {a->middle, b->middle};
            /* A link joins the middles of two edges, and a dive their nearest places. */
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
        const Found *link = &found.items[i];
        bool near = false;
        for (size_t k = 0; k < kept.count; k++) {
            const Found *other = &kept.items[k];
            near = near || (other->kind == link->kind && other->from == link->from && other->to == link->to &&
                            vec_apart(other->start, link->start) < SPACING);
        }
        double top = link->start.v[1] + 0.5;
        Vec over_start = {{link->start.v[0], top, link->start.v[2]}}, over_end = {{link->end.v[0], top, link->end.v[2]}};
        if (near || (link->kind != NAV_DIVE && sight_blocked(walls, over_start, over_end)) || /* a dive is checked already */
            (link->kind == NAV_DROP && !falls_free(areas, link->start, link->end))) {
            continue;
        }
        PUSH(&kept, *link);
        PUSH(&out, (NavLink){link->start, link->end, link->kind, link->kind != NAV_DROP});
    }
    return out;
}
