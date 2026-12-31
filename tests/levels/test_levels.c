/* The export of level archives: every archive is an arena or stands in the report with its reason. */
#include "core/levels/levels.h"
#include "test.h"

static size_t made_parts(void *context, size_t archive)
{
    (void)context;
    return 9 + archive % 2;
}

/* Archive 1 is refused, archives 0 and 2 read a whole level, and archive 3 has a level.json beyond the reach of the game. */
static ArchiveLevel made_level(void *context, size_t archive)
{
    (void)context;
    NEED(archive != 1, "level %zu draws nothing", archive);
    Json *black = json_floats((double[]){0, 0, 0}, 3);
    Json *fog = JSON_NEW({"color", black}, {"near", json_float(1)}, {"far", json_float(9)});
    Json *air = JSON_NEW({"fog", fog}, {"sky", JSON_NEW({"top", black}, {"horizon", black})}, {"sampling", json_text("three-point")});
    ArchiveLevel out = {.metres = archive == 2 ? 0.05 : 0.04, .name = archive == 2 ? "DM-made#The Yard" : nullptr,
                        .surfaces = json_list(), .starts = json_list(),
                        .instances = json_list(), .pickups = json_list(), .sources = json_list(), .own = json_list(),
                        .model = bytes_text("glb"), .collision = bytes_text("mtlm"), .baked = "absent",
                        .view = archive == 2 ? bytes_text("png") : (Bytes){0},
                        .light = {json_floats((double[]){0.5, 0.5, 0.5}, 3), json_floats((double[]){1, 1, 1}, 3), {{0, -1, 0}},
                                  air}};
    json_push(out.surfaces, JSON_NEW({"solid", json_bool(true)}));
    if (archive == 2) {
        Json *path = JSON_NEW({"rise_m", json_float(-2)}, {"run_m", json_float(0)}, {"heading_rad", json_float(0)},
                              {"move_s", json_float(3)}, {"go_delay_s", json_float(0.5)}, {"return_delay_s", json_float(0)});
        Json *platforms = json_list();
        json_push(platforms, JSON_NEW({"instance", json_int(1)}, {"object", json_int(2)}, {"actor", json_int(3)},
                                      {"platform_flags", json_int(4)}, {"path", path}));
        out.mechanisms = JSON_NEW({"schema", json_text("modinstaller.mechanisms/1")}, {"platforms", platforms});
    }
    json_push(out.sources, JSON_NEW({"slot", json_int(5)}));
    json_push(out.own, JSON_NEW({"slot", json_int(5)}));
    if (archive == 3) {
        char *wide = mem((1 << 20) + 1, 1);
        memset(wide, 'a', 1 << 20);
        out.nav = json_text(wide);
    }
    return out;
}

static void every_archive_is_an_arena_or_has_a_reason(void)
{
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Arenas arenas = {0};
    LevelBank bank = {.count = 4, .unit = 0.02, .radius = 20.48, .source = JSON_NEW({"slot", json_int(5)}), .parts = made_parts,
                      .read = made_level};
    levels_export(&pack, &bank, &arenas);
    NEED(arenas.count == 2, "the report is %.*s", (int)pack_bytes(&pack, "data/demo/levels.json").size,
         (const char *)pack_bytes(&pack, "data/demo/levels.json").data);
    CHECK(!strcmp(arenas.items[0].id, "a000") && !strcmp(arenas.items[0].title, "000 Archive"));
    CHECK(!strcmp(arenas.items[1].title, "002 The Yard"));
    CHECK(!arenas.items[0].portrait && !pack_find(&pack, "images/demo/levels/a000.png"));
    CHECK(!strcmp(arenas.items[1].portrait, "images/demo/levels/a002.png") && pack_find(&pack, arenas.items[1].portrait));
    const Json *report = pack_json(&pack, "data/demo/levels.json"), *rows = json_get(report, "levels");
    CHECK(json_get_int(report, "archives") == 4 && json_get_int(report, "arenas") == 2 && json_get_int(report, "refused") == 2);
    CHECK(json_get_number(report, "metres_per_unit") == 0.02);
    CHECK(json_get_number(rows->items[0], "level_metres_per_unit") == 0.04);
    CHECK(json_get_number(rows->items[2], "level_metres_per_unit") == 0.05);
    CHECK(!pack_find(&pack, "levels/demo/a000/mechanisms.json") && pack_find(&pack, "levels/demo/a002/mechanisms.json"));
    CHECK(json_get_number(report, "player_collision_radius") == 20.48);
    CHECK(strstr(json_get_text(rows->items[1], "reason"), "draws nothing") && json_get_int(rows->items[1], "parts") == 10);
    CHECK(strstr(json_get_text(rows->items[3], "reason"), "the game reads") && !pack_find(&pack, "levels/demo/a003/level.glb"));
}

static void an_arena_has_the_light_of_the_cartridge_and_a_shadowed_one(void)
{
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Arenas arenas = {0};
    LevelBank bank = {.count = 1, .unit = 0.01, .radius = 40.96, .source = JSON_NEW({"slot", json_int(5)}), .parts = made_parts,
                      .read = made_level};
    levels_export(&pack, &bank, &arenas);
    const Json *lights = pack_json(&pack, "levels/demo/a000/lights.json");
    const Json *authentic = json_get(json_get(lights, "authentic"), "lights")->items[0];
    const Json *dynamic = json_get(json_get(lights, "dynamic"), "lights")->items[0];
    CHECK(!json_get(authentic, "shadow")->truth && json_get(dynamic, "shadow")->truth);
    CHECK(json_equal(json_get(authentic, "direction"), json_get(dynamic, "direction")));
    CHECK(pack_find(&pack, "levels/demo/a000/atmosphere.json"));
    const Json *lighting = json_get(pack_json(&pack, "levels/demo/a000/level.json"), "lighting");
    CHECK(!strcmp(json_get_text(json_get(lighting, "light_rig"), "form"), "level"));
    CHECK(!strcmp(json_get_text(json_get(lighting, "baked"), "form"), "absent"));
}

static void warps_give_the_starts_that_no_pad_leads_to(void)
{
    Warps warps = {0};
    PUSH(&warps, (Warp){100, {{50, 0, 100}}, 1, 3});
    PUSH(&warps, (Warp){9051, {{0, 0, 0}}, 0, 3});
    PUSH(&warps, (Warp){101, {{0, 0, 0}}, 0, 4});
    Ints pads = {0};
    PUSH(&pads, 9051);
    const LevelFrame turned = {0.02, true}, straight = {0.02, false};
    Json *starts = levels_starts(&warps, 3, &pads, &turned);
    CHECK(starts->count == 1 && json_get_int(starts->items[0], "source") == 100 && json_get_number(starts->items[0], "yaw") == -1);
    double at[3];
    json_numbers(json_get(starts->items[0], "position"), at, 3);
    CHECK(at[0] == 1 && at[2] == -2 && levels_place(&straight, warps.items[0].at).v[2] == 2);
    CHECK(levels_leads_here(&warps, 9051, 3) && !levels_leads_here(&warps, 101, 3));
}

static void the_region_that_stands_most_often_is_taken(void)
{
    Ints numbers = {0};
    static const int held[] = {4, 2, 2, 4, 7};
    for (size_t i = 0; i < COUNT(held); i++) {
        PUSH(&numbers, held[i]);
    }
    CHECK(levels_most(&numbers) == 2);
    REFUSED("no region", (void)levels_most(&(Ints){0}));
}

TestList levels_tests(void)
{
    static const Test tests[] = {
        {"every_archive_is_an_arena_or_has_a_reason", every_archive_is_an_arena_or_has_a_reason},
        {"an_arena_has_the_light_of_the_cartridge_and_a_shadowed_one", an_arena_has_the_light_of_the_cartridge_and_a_shadowed_one},
        {"warps_give_the_starts_that_no_pad_leads_to", warps_give_the_starts_that_no_pad_leads_to},
        {"the_region_that_stands_most_often_is_taken", the_region_that_stands_most_often_is_taken},
    };
    return (TestList){tests, COUNT(tests)};
}
