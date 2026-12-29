/* The pads of a level, from the regions and warps of a made cartridge to level.json and the ways of a navmesh, and the fog of a level with water. */
#include <math.h>

#include "bake.h"
#include "core/files.h"
#include "core/light_rig.h"
#include "core/pads.h"
#include "core/schema.h"
#include "core/seeds.h"
#include "games/turok2/turok2.h"
#include "test.h"

static const double UNIT = 0.02; /* metres */

static Bytes made_table(size_t stride, const Buffer *rows)
{
    Buffer out = {0};
    put_be32(&out, (uint32_t)stride);
    put_be32(&out, (uint32_t)(rows->size / stride));
    put_bytes(&out, bytes_of(rows));
    return bytes_of(&out);
}

static void put_be_float(Buffer *out, float value)
{
    uint32_t word;
    memcpy(&word, &value, sizeof word);
    put_be32(out, word);
}

static void add_warp(Buffer *keys, Buffer *places, int key, Vec at, double yaw, unsigned level)
{
    put_be32(keys, (uint32_t)key);
    for (int k = 0; k < 3; k++) {
        put_be_float(places, (float)at.v[k]);
    }
    put_be_float(places, (float)yaw);
    put_be16(places, level);
    put_be16(places, 0);
}

/* Warp 7 leads into the levels 4 and 3 and twice into 3. */
static Warps made_warps(void)
{
    Buffer keys = {0}, places = {0};
    add_warp(&keys, &places, 5, (Vec){{1, 2, 3}}, 0, 3);
    add_warp(&keys, &places, 7, (Vec){{9, 9, 9}}, 0, 4);
    add_warp(&keys, &places, 7, (Vec){{1000, 0, 1500}}, 0.5, 3);
    add_warp(&keys, &places, 7, (Vec){{2000, 0, 1500}}, 0, 3);
    Bytes cartridge = SET(SET(made_table(4, &keys), made_table(20, &places)));
    const Source source = {.data = cartridge, .sha256 = "made", .identity = JSON_NEW({"serial", json_text("made")})};
    const Layout layout = {.pack = "made", .sha256 = "made", .slots = {{"warps", 0}}};
    return warps_read(&layout, &source);
}

static void a_warp_is_found_in_its_own_level(void)
{
    Warps warps = made_warps();
    CHECK(warps.count == 4 && warps.items[2].at.v[2] == 1500 && warps.items[2].yaw == 0.5);
    CHECK(warps_find(&warps, 7, 3) == &warps.items[2] && warps_find(&warps, 7, 4) == &warps.items[1]);
    CHECK(!warps_find(&warps, 5, 4) && !warps_find(&warps, 6, 3));
    CHECK(turok2_starts(&warps, 5, 3).count == 1);
    REFUSED("starts in level 4", (void)turok2_starts(&warps, 7, 3));
    REFUSED("names no scene 6", (void)turok2_starts(&warps, 6, 3));
}

static void corner(const Json *pad, const char *name, double out[static 3]) { json_numbers(json_get(pad, name), out, 3); }

/* A Turok 2 level with one square region of 200 units at x -1200 and z 1900, whose warp has a number. */
static Archive made_level(unsigned number)
{
    Buffer region = {0};
    put_zeros(&region, 68);
    put_be32(&region, 0x50340040);
    put_be16(&region, number);
    put_zeros(&region, 100 - region.size);
    static Vec points[] = {{{-1200, 300, 1900}}, {{-1200, 300, 2100}}, {{-1000, 300, 2100}}, {{-1000, 300, 1900}}};
    static Walked triangles[] = {{.corner = {0, 1, 2}}, {.corner = {0, 2, 3}}};
    Bytes *regions = mem(1, sizeof *regions);
    regions[0] = bytes_of(&region);
    return (Archive){.name = "made", .regions = {regions, 1}, .points = points, .point_count = 4, .triangles = triangles, .triangle_count = 2};
}

static void a_teleporter_turns_z_over_and_keeps_its_corners_in_order(void)
{
    Warps warps = made_warps();
    Archive level = made_level(7), plain = made_level(0), astray = made_level(5);
    Pads pads = turok2_pads(&level, 3, &warps, UNIT);
    CHECK(pads.teleporters->count == 1 && pads.springs->count == 0);
    double low[3], high[3], to[3];
    const Json *pad = pads.teleporters->items[0];
    corner(pad, "low", low);
    corner(pad, "high", high);
    corner(pad, "destination", to);
    CHECK(low[0] == -24 && low[1] == 5.5 && low[2] == -42 && high[0] == -20 && high[1] == 7.5 && high[2] == -38);
    CHECK(to[0] == 20 && to[1] == 0 && to[2] == -30);
    CHECK(turok2_pads(&plain, 3, &warps, UNIT).teleporters->count == 0);
    REFUSED("leads out of its level", (void)turok2_pads(&astray, 9, &warps, UNIT));
}

/* A start of a level and the exit of a pad with the same warp look the same way in the end: the seeds turn the one, the pad the other. */
static void a_teleporter_looks_as_a_start_from_the_same_warp(void)
{
    PadFloor floor = pad_floor_round((Vec){{0, 0, 0}}, 1);
    static const double turns[] = {0, 0.5, 1.571, -1.571, 3, -3};
    for (size_t i = 0; i < COUNT(turns); i++) {
        Pads pads = pads_new();
        pads_teleporter(&pads, &floor, (Vec){{9, 0, 0}}, turns[i]);
        double start = remainder(-turns[i] + M_PI, 2 * M_PI), yaw = json_get_number(pads.teleporters->items[0], "yaw");
        CHECK(fabs(yaw - start) < 1e-4);
        /* A turn of 0 looks along -z in the source and in the game, and z is turned over between them. */
        CHECK(fabs(-sin(yaw) - -sin(turns[i])) < 1e-4 && fabs(-cos(yaw) - cos(turns[i])) < 1e-4);
    }
}

static void a_floor_on_its_corner_becomes_a_box_of_its_size(void)
{
    const Vec ends[] = {{{0, 1, -2}}, {{-2, 1, 0}}, {{0, 1, 2}}, {{2, 1, 0}}};
    PadFloor diamond = pad_floor(), circle = pad_floor_round((Vec){{5, 1, 5}}, 2);
    pad_floor_add(&diamond, (Vec[]){ends[0], ends[1], ends[2]});
    pad_floor_add(&diamond, (Vec[]){ends[0], ends[2], ends[3]});
    Pads pads = pads_new();
    pads_teleporter(&pads, &diamond, (Vec){{9, 1, 0}}, 0);
    pads_teleporter(&pads, &circle, (Vec){{9, 1, 0}}, 0);
    double low[3], high[3];
    corner(pads.teleporters->items[0], "low", low);
    corner(pads.teleporters->items[0], "high", high);
    CHECK(fabs((high[0] - low[0]) * (high[2] - low[2]) - 8) < 1e-3 && fabs(high[0] + low[0]) < 1e-9);
    corner(pads.teleporters->items[1], "low", low);
    corner(pads.teleporters->items[1], "high", high);
    CHECK(fabs((high[0] - low[0]) * (high[2] - low[2]) - 4 * M_PI) < 1e-2 && fabs(high[2] + low[2] - 10) < 1e-3);
    REFUSED("leads into itself", pads_teleporter(&pads, &circle, (Vec){{5, 1, 5}}, 0));
    REFUSED("a pad has no floor", pads_teleporter(&pads, &(PadFloor){0}, (Vec){{5, 1, 5}}, 0));
}

static void add_sheet(Triangles *out, double x0, double x1, double z0, double z1, double y)
{
    const Vec a = {{x0, y, z0}}, b = {{x0, y, z1}}, c = {{x1, y, z1}}, d = {{x1, y, z0}};
    PUSH(out, (Triangle){{a, b, c}, 0});
    PUSH(out, (Triangle){{a, c, d}, 0});
}

/* The numbers of a side spring of The Altar: a ledge at 6.14 m under an arch, 0.82 m below the place where the curve ends. */
static void a_spring_keeps_the_top_of_its_curve_and_lands_on_the_floor(void)
{
    enum { STEPS = 1000 };
    const double bulge = 3.072;
    const Vec to = {{40.98, 6.96, -91.34}};
    Triangles solid = {0};
    add_sheet(&solid, 30, 42, -95, -85, 6.144);
    add_sheet(&solid, 30, 42, -95, -85, 0);
    add_sheet(&solid, 30, 42, -95, -85, 11.22);
    PadFloor floor = pad_floor_round((Vec){{48.12, 0, -86.02}}, 1);
    Pads pads = pads_new();
    pads_spring(&pads, &floor, to, bulge, &solid);
    double landing[3], top = 0;
    corner(pads.springs->items[0], "landing", landing);
    for (int i = 0; i <= STEPS; i++) {
        double t = (double)i / STEPS;
        top = fmax(top, to.v[1] * t + 4 * bulge * (t - t * t));
    }
    CHECK(landing[0] == 40.98 && landing[1] == 6.144 && landing[2] == -91.34);
    CHECK(fabs(landing[1] + json_get_number(pads.springs->items[0], "rise") - top) < 1e-3);
    CHECK(top + 3.6864 <= 11.23); /* his head stays under the arch */
    REFUSED("where no floor is near", pads_spring(&pads, &floor, (Vec){{40, 9, -90}}, bulge, &solid));
    REFUSED("where no floor is near", pads_spring(&pads, &floor, (Vec){{60, 7, -90}}, bulge, &solid));
    REFUSED("a way without a top", pads_spring(&pads, &floor, to, 0, &solid));
    REFUSED("a way without a top", pads_spring(&pads, &floor, to, 1, &solid));
}

static const Json *level_with_pads(void)
{
    Pads pads = pads_new(), none = pads_new();
    PadFloor floor = pad_floor_round((Vec){{0, 0, 4}}, 1);
    Triangles solid = {0};
    add_sheet(&solid, 20, 30, 0, 8, 6);
    pads_teleporter(&pads, &floor, (Vec){{14, 0, 4}}, 0);
    pads_spring(&pads, &floor, (Vec){{25, 7, 4}}, 3, &solid);
    Json *out = json_read(bytes_text("{\"schema\": \"motech.level/1\", \"name\": \"yard\", \"geometry\": \"levels/demo/yard/level.glb\", "
                                     "\"collision\": \"levels/demo/yard/collision.bin\", \"surfaces\": [{\"solid\": true}], \"starts\": [], "
                                     "\"instances\": [], \"pickups\": []}"), "level");
    pads_set(out, &none);
    CHECK(!json_find(out, "teleporters") && !json_find(out, "springs"));
    pads_set(out, &pads);
    schema_check(out, schema_load("motech.level/1"), "level.json");
    return out;
}

static NavPoly made_poly(double x0, double x1, double y)
{
    return (NavPoly){.verts = {{{x0, y, 1}}, {{x0, y, 7}}, {{x1, y, 7}}, {{x1, y, 1}}}, .neighbours = {-1, -1, -1, -1}, .count = 4,
                     .area = NAV_WALK};
}

static void a_pad_is_a_way_that_leads_on_and_not_back(void)
{
    /* the polygon floats a little over the floor, as those of the bake do */
    NavPoly polys[] = {made_poly(-5, 5, 0.35), made_poly(10, 18, 0.35), made_poly(20, 30, 6.1)};
    NavMesh mesh = {.polys = polys, .poly_count = COUNT(polys)};
    pad_ways(&mesh, level_with_pads());
    CHECK(mesh.link_count == 2 && mesh.links[0].kind == NAV_TELEPORTER && mesh.links[1].kind == NAV_SPRING);
    for (size_t from = 0; from < COUNT(polys); from++) {
        uint8_t found[COUNT(polys)] = {0};
        found[from] = 1;
        nav_reach(nav_steps(&mesh), COUNT(polys), found, false);
        CHECK(found[0] == (from == 0) && found[1] == (from != 2) && found[2] == (from != 1));
    }
    /* No start is on the far floors, so whoever a pad sends there never comes back. */
    static const BakeSettings settings = {.radius = 0.8192, .reach = 1.1264, .height = 3.6864, .climb = 0.6144, .slope = 45, .jump = 2, .drop = 4.5};
    Json *starts = json_list();
    json_push(starts, JSON_NEW({"position", json_floats((double[]){0, 0.35, 4}, 3)}));
    const Json *spawns = JSON_NEW({"starts", starts}, {"items", json_list()}, {"kill", json_list()});
    const Json *waypoints = JSON_NEW({"points", json_list()});
    Triangles areas = {0};
    REFUSED("no way leads back", (void)bake_check_falls(&mesh, &areas, nullptr, 0, spawns, waypoints, &settings));
    NavLink home[] = {mesh.links[0], mesh.links[1], {{{14, 0.35, 4}}, {{0, 0.35, 4}}, NAV_JUMP, true}, {{{25, 6.1, 4}}, {{4, 0.35, 4}}, NAV_DROP, false}};
    mesh.links = home;
    mesh.link_count = COUNT(home);
    CHECK(bake_check_falls(&mesh, &areas, nullptr, 0, spawns, waypoints, &settings) == 0);
}

/* The light of a level with water writes the fog under it, and a level whose light names none is refused. */
static void a_level_with_water_has_a_fog_under_it(void)
{
    static const char *const dynamic =
        "{\"schema\": \"modinstaller.light-dynamic/1\", \"ambient\": [0, 0, 0], \"sun\": {\"color\": [1, 1, 1], \"intensity\": 1, \"direction\": [0, -1, 0]}, "
        "\"fill\": {\"color\": [1, 1, 1], \"intensity\": 1, \"direction\": [0, -1, 0]}, \"lamps\": {\"color\": [1, 1, 1], \"intensity\": 1, \"range\": 9, "
        "\"shadow\": false, \"at\": []}, \"water\": {\"height\": 2, \"color\": [1, 1, 1], \"intensity\": 1, \"range\": 9}}";
    static const char *const fog = "{\"color\": [0, 0, 0], \"near\": 1, \"far\": 2}";
    for (int wet = 0; wet < 2; wet++) {
        for (int named = 0; named < 2; named++) {
            Source source = made_source();
            Pack pack = pack_new("demo", &source, "demo", "1");
            Triangles bed = {0};
            add_sheet(&bed, 0, 8, 0, 8, 0);
            const LevelFiles files = {.base = "levels/demo/yard", .collision = collision_write_triangles(&bed),
                                      .level = json_read(bytes_text(wet ? "{\"surfaces\": [{\"solid\": true, \"water_y\": 3}]}"
                                                                        : "{\"surfaces\": [{\"solid\": true}]}"), "level")};
            Json *air = JSON_NEW({"fog", json_read(bytes_text(fog), "fog")}, {"sampling", json_text("three-point")},
                                 {"sky", json_read(bytes_text("{\"top\": [0, 0, 0], \"horizon\": [0, 0, 0]}"), "sky")});
            if (named) {
                json_set(air, "underwater", json_read(bytes_text(fog), "fog"));
            }
            Json *still = authentic_rig(json_floats((double[]){0, 0, 0}, 3), json_floats((double[]){1, 1, 1}, 3), (Vec){{0, -1, 0}});
            Json *sources = json_list();
            json_push(sources, SOURCE_SPAN(&source, 0, 16, {"slot", 0}));
            if (wet && !named) {
                REFUSED("no underwater fog", (void)light_rig_add(&pack, &files, json_read(bytes_text(dynamic), "dynamic"), still, air, json_list()));
                continue;
            }
            (void)light_rig_add(&pack, &files, json_read(bytes_text(dynamic), "dynamic"), still, air, sources);
            const Json *written = pack_json(&pack, "levels/demo/yard/atmosphere.json");
            schema_check(written, schema_load("motech.atmosphere/1"), "atmosphere.json");
            CHECK((json_find(written, "underwater") != nullptr) == named);
        }
    }
}

TestList pads_tests(void)
{
    static const Test tests[] = {
        {"a_warp_is_found_in_its_own_level", a_warp_is_found_in_its_own_level},
        {"a_teleporter_turns_z_over_and_keeps_its_corners_in_order", a_teleporter_turns_z_over_and_keeps_its_corners_in_order},
        {"a_teleporter_looks_as_a_start_from_the_same_warp", a_teleporter_looks_as_a_start_from_the_same_warp},
        {"a_floor_on_its_corner_becomes_a_box_of_its_size", a_floor_on_its_corner_becomes_a_box_of_its_size},
        {"a_spring_keeps_the_top_of_its_curve_and_lands_on_the_floor", a_spring_keeps_the_top_of_its_curve_and_lands_on_the_floor},
        {"a_pad_is_a_way_that_leads_on_and_not_back", a_pad_is_a_way_that_leads_on_and_not_back},
        {"a_level_with_water_has_a_fog_under_it", a_level_with_water_has_a_fog_under_it},
    };
    return (TestList){tests, COUNT(tests)};
}
