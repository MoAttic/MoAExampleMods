#include "core/seeds.h"

#include <math.h>

#include "core/assets.h"
#include "core/catalog.h"
#include "core/ladder.h"
#include "core/light_rig.h"
#include "core/number.h"
#include "core/pads.h"
#include "core/schema.h"

enum { FEWEST_STARTS = 8 };
static const double APART = 4;   /* metres between two starts */
static const double SCORES = 2.46; /* metres round a base in which the game counts a carried flag */
static const double REACH = 0.7; /* metres that a polygon may miss the ground by */

const Json *nav_settings(void)
{
    const Json *settings = asset_json("schemas/nav-settings.json");
    NEED(!strcmp(json_get_text(settings, "schema"), "modinstaller.nav-settings/1"), "the settings are not modinstaller.nav-settings/1");
    return settings;
}

const Json *seeds_read(Bytes data)
{
    const Json *seeds = json_read(data, "seeds");
    schema_check(seeds, schema_load("modinstaller.nav-seeds/1"), "seeds");
    return seeds;
}

bool is_floor(const Vec corner[static 3], double slope)
{
    Vec normal = triangle_normal(corner);
    return normal.v[1] > cos(slope * (M_PI / 180)) * vec_length(normal);
}

static void corners_of(const Soup *soup, size_t face, Vec out[static 3])
{
    for (int k = 0; k < 3; k++) {
        out[k] = soup->points[soup->faces[face].corner[k]];
    }
}

uint8_t *soup_island(const Soup *soup, const uint8_t *only, Vec place)
{
    int first = -1;
    double least = 0;
    for (size_t i = 0; i < soup->face_count; i++) {
        Vec corner[3];
        double height;
        corners_of(soup, i, corner);
        if ((only && !only[i]) || !triangle_over(corner, place.v[0], place.v[2], 0.01, &height)) {
            continue;
        }
        double drop = place.v[1] - height;
        if (drop >= -0.5 && drop <= 2 && (first < 0 || fabs(drop) < least)) {
            first = (int)i;
            least = fabs(drop);
        }
    }
    NEED(first >= 0, "no floor lies under the island seed");
    uint8_t *joined = mem(soup->point_count, 1), *out = mem(soup->face_count, 1);
    for (int k = 0; k < 3; k++) {
        joined[soup->faces[first].corner[k]] = 1;
    }
    for (bool grew = true; grew;) {
        grew = false;
        for (size_t i = 0; i < soup->face_count; i++) {
            const int *corner = soup->faces[i].corner;
            if (!out[i] && (!only || only[i]) && (joined[corner[0]] || joined[corner[1]] || joined[corner[2]])) {
                joined[corner[0]] = joined[corner[1]] = joined[corner[2]] = 1;
                out[i] = 1;
                grew = true;
            }
        }
    }
    return out;
}

static Json *rounded_place(const double at[static 3])
{
    return json_floats((double[]){rounded(at[0], 4), rounded(at[1], 4), rounded(at[2], 4)}, 3);
}

/* For each kill seed the box over the piece of collision floor under it, from 1 m below to 1.5 m above. */
Json *seeds_kill_boxes(const Json *level, const Soup *soup, const Json *seeds)
{
    double slope = json_get_number(nav_settings(), "slope");
    uint8_t *floors = mem(soup->face_count, 1);
    for (size_t i = 0; i < soup->face_count; i++) {
        Vec corner[3];
        corners_of(soup, i, corner);
        floors[i] = is_floor(corner, slope);
    }
    Json *out = json_list();
    for (size_t i = 0; i < seeds->count; i++) {
        const uint8_t *piece = soup_island(soup, floors, seed_place(level, seeds->items[i]));
        double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
        for (size_t f = 0; f < 9 * soup->face_count; f++) {
            if (piece[f / 9]) {
                double value = soup->points[soup->faces[f / 9].corner[f / 3 % 3]].v[f % 3];
                low[f % 3] = fmin(low[f % 3], value);
                high[f % 3] = fmax(high[f % 3], value);
            }
        }
        low[1] -= 1;
        high[1] += 1.5;
        json_push(out, JSON_NEW({"low", rounded_place(low)}, {"high", rounded_place(high)}));
    }
    return out;
}

/* A seed on the floor of the navmesh. */
typedef struct {
    const Json *seed;
    int poly;
    double at[3];
} Placed;

/* Puts a place of the navmesh on the ground under or over it. Its polygons are coarse, so a start would stand in the rubble. */
static void put_on_ground(const Soup *ground, Vec *at)
{
    enum { STEEPEST = 60 }; /* degrees */
    double nearest = REACH, found = 0;
    for (size_t i = 0; i < ground->face_count; i++) {
        Vec corner[3];
        double height;
        corners_of(ground, i, corner);
        if (triangle_over(corner, at->v[0], at->v[2], 0.01, &height) && fabs(height - at->v[1]) < nearest && is_floor(corner, STEEPEST)) {
            nearest = fabs(height - at->v[1]);
            found = height;
        }
    }
    NEED(nearest < REACH, "no ground lies within %g m of the navmesh at %g, %g, %g", REACH, at->v[0], at->v[1], at->v[2]);
    at->v[1] = found;
}

static Placed *snapped(const Json *level, const NavMesh *mesh, const Soup *ground, const Json *seeds, const char *group)
{
    Placed *out = mem(seeds->count, sizeof *out);
    for (size_t i = 0; i < seeds->count; i++) {
        const Json *seed = seeds->items[i], *kind = json_find(seed, "kind");
        bool swims = kind && !strcmp(kind->text, "swim");
        Vec at;
        out[i].seed = seed;
        out[i].poly = nav_snap(mesh, seed_place(level, seed), swims ? NAV_SWIM : 0, &at);
        NEED(out[i].poly >= 0, "%s: no floor within 1.7 m sideways and 2 m below %s %lld", group, json_get_text(seed, "list"),
             (long long)json_get_int(seed, "number"));
        if (mesh->polys[out[i].poly].area == NAV_WALK) {
            put_on_ground(ground, &at);
        }
        for (int k = 0; k < 3; k++) {
            out[i].at[k] = rounded(at.v[k], 4);
        }
    }
    return out;
}

static void check_starts(const Placed *starts, size_t count, const uint8_t *steps, size_t polys)
{
    NEED(count >= FEWEST_STARTS, "%zu starts are left and %d are needed", count, FEWEST_STARTS);
    for (size_t i = 0; i < count; i++) {
        uint8_t *way = mem(polys, 1);
        way[starts[i].poly] = 1;
        nav_reach(steps, polys, way, false);
        for (size_t k = 0; k < count; k++) {
            NEED(way[starts[k].poly], "the start %zu has no way to the start %zu", i, k);
            double apart[] = {starts[i].at[0] - starts[k].at[0], starts[i].at[1] - starts[k].at[1], starts[i].at[2] - starts[k].at[2]};
            NEED(k == i || length_of(apart, 3) >= APART, "the starts %zu and %zu stand closer than %g m", i, k, APART);
        }
    }
}

/* what names the boxes in a refusal. A list that is no field of the level has none. */
static void check_outside(const Json *boxes, const char *what, const Placed *rows, size_t count)
{
    for (size_t i = 0; boxes && i < boxes->count * count; i++) {
        double low[3], high[3];
        const double *at = rows[i % count].at;
        json_numbers(json_get(boxes->items[i / count], "low"), low, 3);
        json_numbers(json_get(boxes->items[i / count], "high"), high, 3);
        NEED(at[0] < low[0] || at[0] > high[0] || at[1] < low[1] || at[1] > high[1] || at[2] < low[2] || at[2] > high[2],
             "a start, item, point, flag or base lies in a %s at %g, %g, %g", what, at[0], at[1], at[2]);
    }
}

/* The flag and the bases of Capture the Flag. A carrier walks from a start to the flag and on to a base, and whoever falls
 * there starts again, so each has a way from the first start and back. */
static void check_capture(const Placed *flag, const Placed *bases, size_t base_count, const Placed *start, const uint8_t *steps,
                          size_t polys)
{
    uint8_t *out = mem(polys, 1), *back = mem(polys, 1);
    out[start->poly] = back[start->poly] = 1;
    nav_reach(steps, polys, out, false);
    nav_reach(steps, polys, back, true);
    NEED(out[flag->poly] && back[flag->poly], "the flag has no way from the starts or back to them");
    for (size_t i = 0; i < base_count; i++) {
        NEED(out[bases[i].poly] && back[bases[i].poly], "the base %zu has no way from the starts or back to them", i);
        double apart[] = {flag->at[0] - bases[i].at[0], flag->at[1] - bases[i].at[1], flag->at[2] - bases[i].at[2]};
        NEED(length_of(apart, 3) > SCORES, "the flag stands within %g m of the base %zu and would score at once", SCORES, i);
    }
}

SeededLevel seeds_place(const Json *level, const NavMesh *mesh, const Soup *collision, const Json *seeds)
{
    const Json *start_seeds = json_get(seeds, "starts"), *item_seeds = json_get(seeds, "items"),
               *point_seeds = json_get(seeds, "points");
    const Placed *starts = snapped(level, mesh, collision, start_seeds, "starts");
    const Placed *items = snapped(level, mesh, collision, item_seeds, "items");
    const Placed *points = snapped(level, mesh, collision, point_seeds, "points");
    const Json *flag_seed = json_find(seeds, "flag"), *base_seeds = json_find(seeds, "bases");
    NEED(!flag_seed == !base_seeds, "a flag needs bases and bases need a flag");
    const Placed *flag = nullptr, *bases = nullptr;
    if (flag_seed) {
        Json *one = json_list();
        json_push(one, (Json *)flag_seed);
        flag = snapped(level, mesh, collision, one, "flag");
        bases = snapped(level, mesh, collision, base_seeds, "bases");
    }
    const uint8_t *steps = nav_steps(mesh);
    check_starts(starts, start_seeds->count, steps, mesh->poly_count);
    if (flag) {
        check_capture(flag, bases, base_seeds->count, &starts[0], steps, mesh->poly_count);
    }
    nav_check_swim(mesh, steps);
    Json *kill = seeds_kill_boxes(level, collision, json_get(seeds, "kill"));
    check_outside(kill, "kill box", starts, start_seeds->count);
    check_outside(kill, "kill box", items, item_seeds->count);
    /* A pad carries off whoever comes for something on it, and a bot comes again and again. */
    static const char *const pads[][2] = {{"teleporters", "teleporter"}, {"springs", "spring"}};
    for (size_t i = 0; i < COUNT(pads); i++) {
        const Json *boxes = json_find(level, pads[i][0]);
        check_outside(boxes, pads[i][1], starts, start_seeds->count);
        check_outside(boxes, pads[i][1], items, item_seeds->count);
        check_outside(boxes, pads[i][1], points, point_seeds->count);
        if (flag) {
            check_outside(boxes, pads[i][1], flag, 1);
            check_outside(boxes, pads[i][1], bases, base_seeds->count);
        }
    }
    if (flag) {
        check_outside(kill, "kill box", flag, 1);
        check_outside(kill, "kill box", bases, base_seeds->count);
    }
    double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
    for (size_t i = 0; i < mesh->poly_count; i++) {
        for (size_t k = 0; k < 3 * mesh->polys[i].count; k++) {
            low[k % 3] = fmin(low[k % 3], mesh->polys[i].verts[k / 3].v[k % 3]);
            high[k % 3] = fmax(high[k % 3], mesh->polys[i].verts[k / 3].v[k % 3]);
        }
    }
    for (int k = 0; k < 3; k++) {
        low[k] = rounded(low[k], 4);
        high[k] = rounded(high[k], 4);
    }
    double centre[] = {(low[0] + high[0]) / 2, 0, (low[2] + high[2]) / 2};
    Json *start_rows = json_list(), *item_rows = json_list(), *way = json_list();
    for (size_t i = 0; i < start_seeds->count; i++) {
        /* a warp keeps its heading, and every other start looks to the middle of the arena */
        const Json *seed = starts[i].seed;
        double yaw = !strcmp(json_get_text(seed, "list"), "starts")
                         ? json_get_number(json_get(level, "starts")->items[json_get_int(seed, "number")], "yaw")
                         : atan2(centre[0] - starts[i].at[0], centre[2] - starts[i].at[2]);
        yaw = rounded(remainder(yaw + M_PI, 2 * M_PI), 5); /* a fighter with yaw 0 looks along -z, and the level counts from +z */
        json_push(start_rows, JSON_NEW({"position", json_floats(starts[i].at, 3)}, {"yaw", json_float(yaw)}));
    }
    for (size_t i = 0; i < item_seeds->count; i++) {
        json_push(item_rows, JSON_NEW({"kind", json_get(items[i].seed, "kind")}, {"position", json_floats(items[i].at, 3)},
                                      {"seconds", json_get(items[i].seed, "seconds")}));
        json_push(way, JSON_NEW({"kind", json_text("item")}, {"position", json_floats(items[i].at, 3)}));
    }
    for (size_t i = 0; i < point_seeds->count; i++) {
        json_push(way, JSON_NEW({"kind", json_get(points[i].seed, "kind")}, {"position", json_floats(points[i].at, 3)}));
    }
    high[1] = rounded(high[1] + 10, 4);
    Json *bounds = JSON_NEW({"low", json_floats(low, 3)}, {"high", json_floats(high, 3)});
    Json *spawns = JSON_NEW({"schema", json_text("motech.spawns/1")}, {"bounds", bounds}, {"starts", start_rows},
                            {"items", item_rows}, {"kill", kill});
    if (flag) {
        Json *base_rows = json_list();
        for (size_t i = 0; i < base_seeds->count; i++) {
            json_push(base_rows, JSON_NEW({"position", json_floats(bases[i].at, 3)}));
        }
        json_set(spawns, "flag", JSON_NEW({"position", json_floats(flag->at, 3)}));
        json_set(spawns, "bases", base_rows);
    }
    return (SeededLevel){
        .spawns = spawns,
        .waypoints = JSON_NEW({"schema", json_text("motech.waypoints/1")}, {"points", way}),
    };
}

void lift_ways(NavMesh *mesh, const Json *level)
{
    const Json *lifts = json_find(level, "lifts");
    for (size_t i = 0; i < mesh->link_count; i++) {
        NavLink *link = &mesh->links[i];
        double nearest = INFINITY;
        for (size_t k = 0; link->kind == NAV_LIFT && lifts && k < lifts->count; k++) {
            const Json *stops = json_get(lifts->items[k], "stops");
            Vec from, to;
            json_numbers(stops->items[0], from.v, 3);
            json_numbers(stops->items[1], to.v, 3);
            const double away = vec_apart(link->start, from) + vec_apart(link->end, to);
            if (away < nearest) {
                nearest = away;
                link->both = strcmp(json_get(lifts->items[k], "leaves")->items[0]->text, "ridden") != 0;
            }
        }
        NEED(link->kind != NAV_LIFT || nearest < INFINITY, "a lift link has no lift");
    }
}

void level_ways(NavMesh *mesh, const Json *level)
{
    ladder_ways(mesh, level);
    lift_ways(mesh, level);
    pad_ways(mesh, level);
}

void seeds_apply(Pack *pack, const Overlay *overlay)
{
    LevelFiles files = level_files(pack, overlay);
    const char *level = text("%s/level.json", files.base);
    NEED(!strcmp(overlay->base, level), "%s: seeds are made for the level.json beside their file", overlay->file);
    NavMesh mesh = nav_read(pack_bytes(pack, text("%s/navmesh.bin", files.base)), files.collision);
    level_ways(&mesh, files.level);
    Soup soup = collision_read(files.collision);
    SeededLevel made = seeds_place(files.level, &mesh, &soup, seeds_read(overlay->data));
    Json *sources = json_list();
    json_push(sources, overlay->row);
    for (size_t i = 0; i < pack_find(pack, level)->sources->count; i++) {
        json_push(sources, pack_find(pack, level)->sources->items[i]);
    }
    pack_add(pack, overlay->to, json_write(made.spawns, false), sources);
    pack_add(pack, text("%s/waypoints.json", files.base), json_write(made.waypoints, false), sources);
    if (json_find(made.spawns, "flag")) {
        catalog_offer_flag(pack, level);
    }
}
