/* Turok 3: the size of its arenas, their liquids and the walls that its fighters climb. */
#include <math.h>

#include "core/assets.h"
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

static Json *two_surfaces(void)
{
    Json *out = json_list();
    json_push(out, JSON_NEW({"solid", json_bool(true)}));
    json_push(out, JSON_NEW({"solid", json_bool(true)}, {"climb", json_bool(true)}));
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

/* A level of the story grows until its hero is a fighter of Rage Wars, and a level of a match is made for that size already. */
static void a_level_takes_the_size_of_its_fighter(void)
{
    enum { UNITS = 50 }; /* of the game in a metre */
    const Archive story = {0}, match = {.match = true};
    CHECK(fabs(114.688 * archive_metres(&story) * UNITS - 184.32) < 1e-9);
    CHECK(fabs(184.32 * archive_metres(&match) * UNITS - 184.32) < 1e-9);
    CHECK(18.22 * archive_metres(&story) * UNITS < 30.72); /* its stairs stay lower than a step */
}

static void every_arena_has_a_name_and_a_level_of_its_own(void)
{
    int matches = 0, story = 0;
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        const ArenaRow *row = &TUROK3_ARENAS[i];
        CHECK(row->id && row->title && row->archive_count >= 1 && row->archive_count <= MOST_ARCHIVES && strlen(row->title) <= 32);
        matches += row->archives[0] >= 100 && row->archives[0] <= 124 && row->archive_count == 1;
        story += row->archives[0] < 70 && row->archive_count == 1;
        CHECK(!row->cut || (row->cut->x[0] < row->cut->x[1] && row->cut->z[0] < row->cut->z[1]));
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(row->id, TUROK3_ARENAS[k].id) && strcmp(row->title, TUROK3_ARENAS[k].title));
            CHECK(row->archives[0] != TUROK3_ARENAS[k].archives[0]);
        }
    }
    CHECK(matches == 25 && story == 25);
}

static void every_arena_has_its_navmesh_its_light_and_its_tour(void)
{
    static const char *const forms[][2] = {{"nav", "/navmesh.bin"}, {"nav", "/seeds.json"}, {"lights", ".json"}, {"light", ".json"},
                                           {"camera", ".json"}, {"audio", ".json"}};
    for (size_t i = 0; i < ARENA_ROWS * COUNT(forms); i++) {
        const ArenaRow *row = &TUROK3_ARENAS[i / COUNT(forms)];
        if (row->archive_count == 1 && row->archives[0] < 100) {
            continue; /* a level of the story gets its overlays with its chapter */
        }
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
    Json *surfaces = two_surfaces();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(solid.count == 6 && surfaces->count == 3);
    CHECK(area_at(&solid, surfaces, 3) == 16 && area_at(&solid, surfaces, -1) == 24);
    CHECK(water_of(surfaces, &solid.items[0]) == 3 && !json_find(surfaces->items[2], "damage"));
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
    Json *surfaces = two_surfaces();
    liquid_mark(&solid, &pools, &faces, 1, surfaces);
    CHECK(area_at(&solid, surfaces, 2.9) == 16 && surfaces->count == 3);
    CHECK(json_get_number(surfaces->items[2], "damage") == 5);
}

/* A tunnel leads from a pool to a well that stands higher. Its bed is one sheet, and each part of it gets the height over it. */
static void a_bed_under_two_heights_is_cut(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 10, 0);
    add_pool(&pools, 0, 4, 0, 6, 3, 0);
    add_pool(&pools, 0, 4, 6, 10, 5, 0);
    Json *surfaces = two_surfaces();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(surfaces->count == 4);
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
    Json *surfaces = two_surfaces();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(area_at(&solid, surfaces, 1.3) == 16 && surfaces->count == 3);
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
    Json *surfaces = two_surfaces();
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
    Json *surfaces = two_surfaces();
    liquid_mark(&solid, &(Pools){0}, &(Doubles){0}, 1, surfaces);
    CHECK(solid.count == 2 && surfaces->count == 2 && solid.items[0].surface == SURFACE_GROUND);
}

/* A mesh of one metre in a box twice as wide lies inside it and does not fill it, and one that reaches past its box does neither. */
static void a_stored_box_may_be_wider_than_its_mesh(void)
{
    Corner corners[2] = {{.position = {{-1, -1, -1}}}, {.position = {{1, 1, 1}}}};
    Batch batch = {.corners = corners, .corner_count = 2};
    Batches batches = {.items = &batch, .count = 1};
    const Matrix matrix = level_placement((Vec){0}, (Vec){{1, 1, 1}}, (Quat){{0, 0, 0, 1}}, 1);
    const double wide[6] = {-10, -10, -10, 10, 10, 10}, small[6] = {0, 0, 0, 0.5, 0.5, 0.5};
    CHECK(level_holds(&matrix, wide, 3, &batches, 1) && !level_fits(&matrix, wide, 3, &batches, 1));
    CHECK(!level_holds(&matrix, small, 0, &batches, 1) && !level_fits(&matrix, small, 0, &batches, 1));
}

/* A floor that reaches past the box ends at its side, and four walls look into the box. */
static void a_cut_ends_the_ground_and_closes_it(void)
{
    Triangles solid = {0};
    add_sheet(&solid, 0, 20, 0, 4, 0);
    add_sheet(&solid, 30, 40, 0, 4, 0);
    cut_close(&solid, &(Cut){{0, 10}, {0, 4}});
    double floor = 0;
    int walls = 0;
    for (size_t i = 0; i < solid.count; i++) {
        const Vec *corner = solid.items[i].corner;
        Vec normal = triangle_normal(corner);
        Vec middle = vec_scaled(vec_add(vec_add(corner[0], corner[1]), corner[2]), 1 / 3.0);
        for (int k = 0; k < 3; k++) {
            CHECK(corner[k].v[0] >= 0 && corner[k].v[0] <= 10);
        }
        if (normal.v[1] > 0) {
            floor += vec_length(normal) / 2;
        } else {
            walls++;
            CHECK(normal.v[0] * (5 - middle.v[0]) + normal.v[2] * (2 - middle.v[2]) > 0);
        }
    }
    CHECK(fabs(floor - 40) < 1e-9 && walls == 8);
}

static void only_what_reaches_into_a_cut_is_in_the_arena(void)
{
    const Cut cut = {{0, 10}, {0, 4}};
    CHECK(cut_reaches(&cut, (Vec){{-5, 0, 1}}, (Vec){{1, 0, 2}}));
    CHECK(!cut_reaches(&cut, (Vec){{11, 0, 1}}, (Vec){{12, 0, 2}}));
    CHECK(!cut_reaches(&cut, (Vec){{1, 0, 5}}, (Vec){{2, 0, 6}}));
}

/* A wall to climb at z 0 that looks to +z, from one height to another. */
static void add_wall(Triangles *out, double low, double high)
{
    Vec a = {{0, low, 0}}, b = {{4, low, 0}}, c = {{4, high, 0}}, d = {{0, high, 0}};
    PUSH(out, (Triangle){{a, b, c}, SURFACE_CLIMB});
    PUSH(out, (Triangle){{a, c, d}, SURFACE_CLIMB});
}

static void a_wall_with_a_ramp_behind_it_is_a_ladder(void)
{
    Triangles solid = {0};
    add_wall(&solid, 0, 6);
    add_sheet(&solid, 0, 4, 0, 8, 0);
    Vec a = {{0, 10, -8}}, b = {{0, 6, 0}}, c = {{4, 6, 0}}, d = {{4, 10, -8}};
    PUSH(&solid, (Triangle){{a, b, c}, SURFACE_GROUND});
    PUSH(&solid, (Triangle){{a, c, d}, SURFACE_GROUND});
    Json *rows = climb_rows(&solid);
    CHECK(rows->count == 1);
    double foot[3], head[3];
    json_numbers(json_get(rows->items[0], "foot"), foot, 3);
    json_numbers(json_get(rows->items[0], "head"), head, 3);
    CHECK(foot[1] == 0 && foot[2] == 1.25 && head[1] == 6.625 && head[2] == -1.25);
}

static void a_wall_that_begins_under_the_floor_is_a_ladder(void)
{
    Triangles solid = {0};
    add_wall(&solid, -3, 6);
    add_sheet(&solid, 0, 4, 0, 8, 0);
    add_sheet(&solid, 0, 4, -8, 0, 6);
    Json *rows = climb_rows(&solid);
    CHECK(rows->count == 1 && json_number(json_get(rows->items[0], "foot")->items[1]) == 0);
}

static void a_plain_ladder_is_found_once_and_a_wall_to_nowhere_never(void)
{
    Triangles solid = {0}, bare = {0};
    add_wall(&solid, 0, 6);
    add_sheet(&solid, 0, 4, 0, 8, 0);
    add_sheet(&solid, 0, 4, -8, 0, 6);
    CHECK(climb_rows(&solid)->count == 1);
    add_wall(&bare, 0, 6);
    add_sheet(&bare, 0, 4, 0, 8, 0);
    CHECK(climb_rows(&bare)->count == 0);
}

TestList turok3_tests(void)
{
    static const Test tests[] = {
        {"a_level_takes_the_size_of_its_fighter", a_level_takes_the_size_of_its_fighter},
        {"every_arena_has_a_name_and_a_level_of_its_own", every_arena_has_a_name_and_a_level_of_its_own},
        {"every_arena_has_its_navmesh_its_light_and_its_tour", every_arena_has_its_navmesh_its_light_and_its_tour},
        {"only_floors_that_lie_in_a_pool_are_wet", only_floors_that_lie_in_a_pool_are_wet},
        {"a_liquid_stands_as_high_as_its_drawn_face", a_liquid_stands_as_high_as_its_drawn_face},
        {"a_bed_under_two_heights_is_cut", a_bed_under_two_heights_is_cut},
        {"a_liquid_ends_under_a_roof", a_liquid_ends_under_a_roof},
        {"a_bridge_lowers_only_what_lies_under_it", a_bridge_lowers_only_what_lies_under_it},
        {"a_ramp_on_the_edge_becomes_a_floor", a_ramp_on_the_edge_becomes_a_floor},
        {"an_arena_without_a_pool_stays_as_it_is", an_arena_without_a_pool_stays_as_it_is},
        {"a_stored_box_may_be_wider_than_its_mesh", a_stored_box_may_be_wider_than_its_mesh},
        {"a_cut_ends_the_ground_and_closes_it", a_cut_ends_the_ground_and_closes_it},
        {"only_what_reaches_into_a_cut_is_in_the_arena", only_what_reaches_into_a_cut_is_in_the_arena},
        {"a_wall_with_a_ramp_behind_it_is_a_ladder", a_wall_with_a_ramp_behind_it_is_a_ladder},
        {"a_wall_that_begins_under_the_floor_is_a_ladder", a_wall_that_begins_under_the_floor_is_a_ladder},
        {"a_plain_ladder_is_found_once_and_a_wall_to_nowhere_never", a_plain_ladder_is_found_once_and_a_wall_to_nowhere_never},
    };
    return (TestList){tests, COUNT(tests)};
}
