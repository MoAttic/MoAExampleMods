#include "core/pads.h"

#include <math.h>

#include "core/files.h"
#include "core/level.h"
#include "core/number.h"

enum { WARP = 20, MOST_PADS = 32 };             /* bytes of a row, and the pads of one kind that the game takes */
static const double UNDER = 0.5, OVER = 1.5;    /* metres that a box reaches under and over its floor, for feet that hop or sink in */
static const double DEEPEST = 2;                /* metres that a throw may end over the floor */
static const double STAND = 0.7;                /* a face whose normal points up less than this is too steep to stand on */

Warps warps_read(const Layout *layout, const Source *source)
{
    Span span = layout_span(layout, source, "warps");
    BytesList parts = members(cut(source->data, span.start, span.end));
    BytesList keys = table(plain(member(&parts, 0)), 4, false, 0), places = table(plain(member(&parts, 1)), WARP, false, 0);
    NEED(keys.count == places.count, "the warp table has %zu numbers and %zu places", keys.count, places.count);
    Warps out = {.source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(layout, "warps")})};
    for (size_t i = 0; i < keys.count; i++) {
        Bytes row = places.items[i];
        PUSH(&out, (Warp){(int)be32(keys.items[i], 0), {{be_float(row, 0), be_float(row, 4), be_float(row, 8)}}, be_float(row, 12), be16(row, 16)});
    }
    return out;
}

const Warp *warps_find(const Warps *warps, int key, size_t level)
{
    for (size_t i = 0; i < warps->count; i++) {
        if (warps->items[i].key == key && warps->items[i].level == level) {
            return &warps->items[i];
        }
    }
    return nullptr;
}

PadFloor pad_floor(void) { return (PadFloor){{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}, 0}; }

void pad_floor_add(PadFloor *floor, const Vec corner[static 3])
{
    for (int i = 0; i < 9; i++) {
        double value = corner[i / 3].v[i % 3];
        floor->low[i % 3] = fmin(floor->low[i % 3], value);
        floor->high[i % 3] = fmax(floor->high[i % 3], value);
    }
    floor->area += fabs(triangle_normal(corner).v[1]) / 2;
}

PadFloor pad_floor_round(Vec middle, double radius)
{
    const double *at = middle.v;
    return (PadFloor){{at[0] - radius, at[1], at[2] - radius}, {at[0] + radius, at[1], at[2] + radius}, M_PI * radius * radius};
}

static Vec middle_of(const PadFloor *floor)
{
    return (Vec){{(floor->low[0] + floor->high[0]) / 2, (floor->low[1] + floor->high[1]) / 2, (floor->low[2] + floor->high[2]) / 2}};
}

/* Appends a pad with its box and the place it leads to, and answers it. */
static Json *add_pad(Json *list, const PadFloor *floor, const char *name, Vec to)
{
    double wide = (floor->high[0] - floor->low[0]) * (floor->high[2] - floor->low[2]);
    NEED(floor->area > 0 && wide > 0, "a pad has no floor");
    double part = sqrt(fmin(1, floor->area / wide));
    Vec middle = middle_of(floor), low = {{0, floor->low[1] - UNDER, 0}}, high = {{0, floor->high[1] + OVER, 0}};
    for (int k = 0; k < 3; k += 2) {
        double half = part * (floor->high[k] - floor->low[k]) / 2;
        low.v[k] = middle.v[k] - half;
        high.v[k] = middle.v[k] + half;
    }
    bool outside = false;
    for (int k = 0; k < 3; k++) {
        outside = outside || to.v[k] < low.v[k] || to.v[k] > high.v[k];
    }
    NEED(outside, "a pad at %g, %g, %g leads into itself", middle.v[0], middle.v[1], middle.v[2]);
    NEED(list->count < MOST_PADS, "a level has more than %d pads of one kind", MOST_PADS);
    Json *out = JSON_NEW({"low", rounded_vec(low)}, {"high", rounded_vec(high)}, {name, rounded_vec(to)});
    json_push(list, out);
    return out;
}

Pads pads_new(void) { return (Pads){json_list(), json_list()}; }

void pads_teleporter(Pads *pads, const PadFloor *floor, Vec to, double yaw)
{
    json_set(add_pad(pads->teleporters, floor, "destination", to), "yaw", json_float(rounded(remainder(M_PI - yaw, 2 * M_PI), 5) + 0.0));
}

/* The highest floor under a place. */
static double floor_under(const Triangles *solid, Vec at)
{
    double out = -INFINITY, height;
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        Vec normal = triangle_normal(corner);
        if (normal.v[1] > STAND * vec_length(normal) && triangle_over(corner, at.v[0], at.v[2], 1e-4, &height) && height <= at.v[1]) {
            out = fmax(out, height);
        }
    }
    NEED(at.v[1] - out <= DEEPEST, "a spring throws to %g, %g, %g, where no floor is near", at.v[0], at.v[1], at.v[2]);
    return out;
}

void pads_spring(Pads *pads, const PadFloor *floor, Vec to, double bulge, const Triangles *solid)
{
    /* The way is start + climb t + 4 bulge (t - t t) for t from 0 to 1, whose top is where 8 bulge t is climb + 4 bulge. */
    double start = middle_of(floor).v[1], climb = to.v[1] - start, steep = climb + 4 * bulge;
    NEED(bulge > 0 && steep > 0 && steep <= 8 * bulge, "a spring throws to %g, %g, %g on a way without a top", to.v[0], to.v[1], to.v[2]);
    double top = start + steep * steep / (16 * bulge);
    to.v[1] = floor_under(solid, to);
    json_set(add_pad(pads->springs, floor, "landing", to), "rise", json_float(rounded(top - fmax(start, to.v[1]), 4)));
}

void pads_set(Json *level, const Pads *pads)
{
    if (pads->teleporters->count) {
        json_set(level, "teleporters", pads->teleporters);
    }
    if (pads->springs->count) {
        json_set(level, "springs", pads->springs);
    }
}

void pad_ways(NavMesh *mesh, const Json *level)
{
    static const struct {
        const char *list, *place;
        int kind;
    } LISTS[] = {{"teleporters", "destination", NAV_TELEPORTER}, {"springs", "landing", NAV_SPRING}};
    for (size_t n = 0; n < COUNT(LISTS); n++) {
        const Json *rows = json_find(level, LISTS[n].list);
        size_t count = rows ? rows->count : 0;
        NavLink *links = mem(mesh->link_count + count, sizeof *links);
        for (size_t i = 0; i < mesh->link_count; i++) {
            links[i] = mesh->links[i];
        }
        for (size_t i = 0; i < count; i++) {
            NavLink *way = &links[mesh->link_count + i];
            Vec low, high;
            *way = (NavLink){.kind = LISTS[n].kind};
            json_numbers(json_get(rows->items[i], "low"), low.v, 3);
            json_numbers(json_get(rows->items[i], "high"), high.v, 3);
            json_numbers(json_get(rows->items[i], LISTS[n].place), way->end.v, 3);
            way->start = vec_scaled(vec_add(low, high), 0.5);
        }
        mesh->links = links;
        mesh->link_count += count;
    }
}
