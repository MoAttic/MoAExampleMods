/* Turok 3: its arenas and their liquids. */
#include <math.h>

#include "core/assets.h"
#include "core/normalization.h"
#include "core/seeds.h"
#include "games/turok3/turok3.h"
#include "test.h"

/* A level sheet that looks up. */
static void add_sheet(Triangles *out, double x0, double x1, double z0, double z1, double y)
{
    Vec a = {{x0, y, z0}}, b = {{x0, y, z1}}, c = {{x1, y, z1}}, d = {{x1, y, z0}};
    PUSH(out, (Triangle){{a, b, c}, SURFACE_GROUND});
    PUSH(out, (Triangle){{a, c, d}, SURFACE_GROUND});
}

/* Two pools over a rectangle of the ground plan. The source turns z over. */
static void add_pool(Pools *out, double x0, double x1, double z0, double z1, double top, double damage)
{
    PUSH(out, (Pool){.x = {x0, x0, x1}, .z = {-z0, -z1, -z1}, .top = top, .damage = damage});
    PUSH(out, (Pool){.x = {x0, x1, x1}, .z = {-z0, -z1, -z0}, .top = top, .damage = damage});
}

static Json *dry_surface(void)
{
    Json *out = json_list();
    json_push(out, JSON_NEW({"solid", json_bool(true)}));
    return out;
}

static double water_of(const Json *surfaces, const Triangle *t)
{
    const Json *height = json_find(surfaces->items[t->surface], "water_y");
    return height ? json_number(height) : -1;
}

static double area_at(const Triangles *solid, const Json *surfaces, double water)
{
    double out = 0;
    for (size_t i = 0; i < solid->count; i++) {
        out += water_of(surfaces, &solid->items[i]) == water ? vec_length(triangle_normal(solid->items[i].corner)) / 2 : 0;
    }
    return out;
}

static void every_arena_is_a_level_of_the_matches_with_a_name_of_its_own(void)
{
    CHECK(ARENA_ROWS == 25);
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        const ArenaRow *row = &TUROK3_ARENAS[i];
        CHECK(row->id && row->title && strlen(row->title) <= 32 && row->archive >= 100 && row->archive <= 124);
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(row->id, TUROK3_ARENAS[k].id) && strcmp(row->title, TUROK3_ARENAS[k].title));
            CHECK(row->archive != TUROK3_ARENAS[k].archive);
        }
    }
}

static void every_arena_has_its_navmesh_its_light_and_its_tour(void)
{
    static const char *const forms[][2] = {{"nav", "/navmesh.bin"}, {"nav", "/seeds.json"}, {"lights", ".json"}, {"light", ".json"},
                                           {"camera", ".json"}, {"audio", ".json"}};
    for (size_t i = 0; i < ARENA_ROWS * COUNT(forms); i++) {
        const ArenaRow *row = &TUROK3_ARENAS[i / COUNT(forms)];
        const char *const *form = forms[i % COUNT(forms)];
        const char *path = text("overlays/turok3/%s/%s%s", form[0], row->id, form[1]);
        bool found = false;
        for (size_t k = 0; k < assets()->count; k++) {
            found = found || !strcmp(assets()->items[k].name, path);
        }
        CHECK(found);
    }
}

static void only_floors_that_lie_in_a_pool_are_wet(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 4, 0);  /* the bed */
    add_sheet(&solid, 0, 4, 0, 4, 5);  /* a bridge over it */
    add_sheet(&solid, 4, 6, 0, 4, 0);  /* a sill that reaches out of the pool */
    add_pool(&pools, 0, 4, 0, 4, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(solid.count == 6 && surfaces->count == 2);
    CHECK(area_at(&solid, surfaces, 3) == 16 && area_at(&solid, surfaces, -1) == 24);
    CHECK(water_of(surfaces, &solid.items[0]) == 3 && !json_find(surfaces->items[1], "damage"));
}

static void a_floor_is_dry_where_the_pools_end_within_it(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 10, 0, 10, 0); /* every corner lies in a pool, and a bay from x 4 to 6 reaches in from one side */
    add_pool(&pools, 0, 4, 0, 10, 3, 0);
    add_pool(&pools, 6, 10, 0, 10, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(surfaces->count == 2);
    CHECK(fabs(area_at(&solid, surfaces, 3) - 80) < 1e-9 && fabs(area_at(&solid, surfaces, -1) - 20) < 1e-9);
}

static void a_liquid_stands_as_high_as_its_drawn_face(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    Doubles faces = {0};
    PUSH(&faces, 9);
    PUSH(&faces, 2.9);
    add_sheet(&solid, 0, 4, 0, 4, 0);
    add_pool(&pools, 0, 4, 0, 4, 3, 5);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &faces, 1, surfaces);
    CHECK(area_at(&solid, surfaces, 2.9) == 16 && surfaces->count == 2);
    CHECK(json_get_number(surfaces->items[1], "damage") == 5);
}

/* A tunnel leads from a pool to a well that stands higher. Its bed is one sheet, and each part of it gets the height over it. */
static void a_bed_under_two_heights_is_cut(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 10, 0);
    add_pool(&pools, 0, 4, 0, 6, 3, 0);
    add_pool(&pools, 0, 4, 6, 10, 5, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(surfaces->count == 3);
    CHECK(fabs(area_at(&solid, surfaces, 3) - 24) < 1e-9 && fabs(area_at(&solid, surfaces, 5) - 16) < 1e-9);
}

/* The pool of a tunnel is higher than its roof, and the liquid ends under the roof. */
static void a_liquid_ends_under_a_roof(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 4, 0);
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 4}}, {{0, 2, 4}}}, SURFACE_GROUND});
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 0}}, {{4, 2, 4}}}, SURFACE_GROUND});
    add_pool(&pools, 0, 4, 0, 4, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(area_at(&solid, surfaces, 1.3) == 16 && surfaces->count == 2);
}

/* A bridge hangs into one end of a pool, and only the bed under it gets the lower height. */
static void a_bridge_lowers_only_what_lies_under_it(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 10, 0);
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 3}}, {{0, 2, 3}}}, SURFACE_GROUND});
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 0}}, {{4, 2, 3}}}, SURFACE_GROUND});
    add_pool(&pools, 0, 4, 0, 10, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(fabs(area_at(&solid, surfaces, 1.3) - 12) < 1e-9 && fabs(area_at(&solid, surfaces, 3) - 28) < 1e-9);
}

/* Only a ramp of 45 degrees sinks, with each face that shares its top, so no gap opens. */
static void a_ramp_on_the_edge_becomes_a_floor(void)
{
    Triangles solid = {0};
    Vec low = {{0, 0, 0}}, side = {{4, 0, 0}}, top = {{0, 6, -6}}, back = {{4, 6, -6}}, far = {{0, 6, -9}};
    PUSH(&solid, (Triangle){{low, side, top}, SURFACE_GROUND});
    PUSH(&solid, (Triangle){{top, back, far}, SURFACE_GROUND});
    CHECK(!is_floor(solid.items[0].corner, 45));
    ease_ramps(&solid);
    CHECK(is_floor(solid.items[0].corner, 45) && solid.items[0].corner[0].v[1] == 0);
    CHECK(solid.items[0].corner[2].v[1] == 5.99 && solid.items[1].corner[0].v[1] == 5.99);
    Triangles gentle = {0};
    PUSH(&gentle, (Triangle){{low, side, {{0, 3, -6}}}, SURFACE_GROUND});
    ease_ramps(&gentle);
    CHECK(gentle.items[0].corner[2].v[1] == 3);
}

static void an_arena_without_a_pool_stays_as_it_is(void)
{
    Triangles solid = {0};
    add_sheet(&solid, 0, 4, 0, 4, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &(Pools){0}, &(Doubles){0}, 1, surfaces);
    CHECK(solid.count == 2 && surfaces->count == 1 && solid.items[0].surface == SURFACE_GROUND);
}

/* A level of 15 parts whose part 14 is the given set, the other parts empty. */
static BytesList level_of(Bytes colours)
{
    BytesList out = {.items = mem(15, sizeof *out.items), .count = 15};
    out.items[14] = colours;
    return out;
}

static void the_colours_of_a_level_are_counted_by_placed_object(void)
{
    static const uint8_t empty[8] = {0, 0, 0, 0, 0, 0, 0, 8}, record[8] = {0, 0, 0, 0, 1, 2, 3}, strange[8] = {0, 0, 0, 3};
    Bytes none = {empty, sizeof empty}, one = SET((Bytes){record, sizeof record});
    BytesList coloured = level_of(SET(none, one, none)), plain_one = level_of(SET(none, none));
    CHECK(turok3_coloured(&coloured, 3) == 1 && turok3_coloured(&plain_one, 2) == 0);
    REFUSED("3 colour members for 2 placed objects", (void)turok3_coloured(&coloured, 2));
    BytesList bad = level_of(SET(SET((Bytes){strange, sizeof strange})));
    REFUSED("unknown kind 3", (void)turok3_coloured(&bad, 1));
}

/* The fighters of this pack, and no other one. test_scope.c holds the lists of the other packs. */
static void the_pack_holds_exactly_the_allowed_fighters(void)
{
    static const char *const allowed[] = {"danielle", "joseph",  "joshua",   "adon",   "spawn",     "spawn_grunt",
                                          "guard",    "warrior", "ancient",  "scientist", "legionnaire", "magmite",
                                          "lost_one", "infestoid", "slave", "swat",   "raptor"};
    CHECK(COUNT(allowed) == FIGHTER_COUNT);
    for (size_t i = 0; i < COUNT(allowed) && i < FIGHTER_COUNT; i++) {
        CHECK(!strcmp(TUROK3_FIGHTERS[i].id, allowed[i]));
    }
}

static void a_level_has_the_unit_of_the_normalization(void)
{
    CHECK(fabs(normalization_level_unit(normalization(), "turok3") - TUROK3_METRES) < 1e-9);
}

TestList turok3_tests(void)
{
    static const Test tests[] = {
        {"a_level_has_the_unit_of_the_normalization", a_level_has_the_unit_of_the_normalization},
        {"the_pack_holds_exactly_the_allowed_fighters", the_pack_holds_exactly_the_allowed_fighters},
        {"the_colours_of_a_level_are_counted_by_placed_object", the_colours_of_a_level_are_counted_by_placed_object},
        {"every_arena_is_a_level_of_the_matches_with_a_name_of_its_own", every_arena_is_a_level_of_the_matches_with_a_name_of_its_own},
        {"every_arena_has_its_navmesh_its_light_and_its_tour", every_arena_has_its_navmesh_its_light_and_its_tour},
        {"only_floors_that_lie_in_a_pool_are_wet", only_floors_that_lie_in_a_pool_are_wet},
        {"a_floor_is_dry_where_the_pools_end_within_it", a_floor_is_dry_where_the_pools_end_within_it},
        {"a_liquid_stands_as_high_as_its_drawn_face", a_liquid_stands_as_high_as_its_drawn_face},
        {"a_bed_under_two_heights_is_cut", a_bed_under_two_heights_is_cut},
        {"a_liquid_ends_under_a_roof", a_liquid_ends_under_a_roof},
        {"a_bridge_lowers_only_what_lies_under_it", a_bridge_lowers_only_what_lies_under_it},
        {"a_ramp_on_the_edge_becomes_a_floor", a_ramp_on_the_edge_becomes_a_floor},
        {"an_arena_without_a_pool_stays_as_it_is", an_arena_without_a_pool_stays_as_it_is},
    };
    return (TestList){tests, COUNT(tests)};
}
