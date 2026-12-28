/* The ground of Turok 2 levels, made in code: ladders, lava, water and platforms. Places are source units until the ground is made. */
#include <math.h>

#include "games/turok2/turok2.h"
#include "test.h"

enum { DRY, LAVA, POOL, REGIONS };
static const double WATER = 300;

static void put_float_be(uint8_t *at, float value)
{
    uint32_t word;
    memcpy(&word, &value, sizeof word);
    for (int i = 0; i < 4; i++) {
        at[i] = (uint8_t)(word >> (24 - 8 * i));
    }
}

/* A level with three regions: a dry one, one whose floor does 5 of damage and one with water up to WATER. */
static Archive made_level(void)
{
    Bytes *regions = mem(REGIONS, sizeof *regions);
    for (int i = 0; i < REGIONS; i++) {
        uint8_t *row = mem(100, 1);
        row[69] = i == LAVA ? 0x08 : 0;
        row[81] = 5;
        put_float_be(row + 32, i == POOL ? (float)WATER : 0);
        regions[i] = (Bytes){row, 100};
    }
    return (Archive){.name = "made", .regions = {regions, REGIONS}, .points = mem(256, sizeof(Vec)), .triangles = mem(256, sizeof(Walked))};
}

/* Two triangles over four corners, linked to each other and to nothing else. */
static size_t add_square(Archive *level, const Vec corner[static 4], int region, int flags)
{
    int first = (int)level->point_count, number = (int)level->triangle_count;
    for (int i = 0; i < 4; i++) {
        level->points[level->point_count++] = corner[i];
    }
    level->triangles[level->triangle_count++] = (Walked){region, flags, {first, first + 1, first + 2}, {OPEN_EDGE, OPEN_EDGE, number + 1}};
    level->triangles[level->triangle_count++] = (Walked){region, flags, {first, first + 2, first + 3}, {number, OPEN_EDGE, OPEN_EDGE}};
    return (size_t)number;
}

static size_t add_floor(Archive *level, double x0, double x1, double z0, double z1, double y, int region, int flags)
{
    return add_square(level, (Vec[]){{{x0, y, z0}}, {{x0, y, z1}}, {{x1, y, z1}}, {{x1, y, z0}}}, region, flags);
}

/* A face of 100 units across x that looks along -z, and leans back by some units at its top. */
static size_t add_face(Archive *level, double x, double z, double low, double high, double lean, int region, int flags)
{
    return add_square(level, (Vec[]){{{x, low, z - lean}}, {{x, high, z}}, {{x + 100, high, z}}, {{x + 100, low, z - lean}}}, region, flags);
}

static Starts match(void) { return (Starts){.source = json_list()}; }

/* The triangles of a surface. */
static size_t count_of(const Triangles *solid, int surface)
{
    size_t out = 0;
    for (size_t i = 0; i < solid->count; i++) {
        out += solid->items[i].surface == surface;
    }
    return out;
}

static double number_of(const Json *surfaces, size_t surface, const char *key) { return json_get_number(surfaces->items[surface], key); }

static void a_ladder_of_the_mesh_is_climbed_and_a_leaning_one_too(void)
{
    static const double leans[] = {0, 55}; /* 55 of 300 units is the steepest lean of a ladder of the matches */
    for (size_t i = 0; i < COUNT(leans); i++) {
        Archive level = made_level();
        Starts starts = match();
        Json *surfaces;
        add_floor(&level, 0, 500, -500, -leans[i], 0, DRY, 0);
        add_floor(&level, 0, 500, 0, 500, 300, DRY, 0);
        add_face(&level, 200, 0, 0, 300, leans[i], DRY, WALKED_WALL | WALKED_LADDER);
        Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
        CHECK(solid.count == 6 && count_of(&solid, SURFACE_CLIMB) == 2 && surfaces->count == SURFACES);
        CHECK(json_get(surfaces->items[SURFACE_CLIMB], "climb")->truth);
        const Json *rows = ground_ladders(&solid);
        CHECK(rows->count == 1);
        Vec foot, head;
        json_numbers(json_get(rows->items[0], "foot"), foot.v, 3);
        json_numbers(json_get(rows->items[0], "head"), head.v, 3);
        /* z turns over, so the foot lies on the positive side. */
        CHECK(foot.v[1] == 0 && head.v[1] == 6 && foot.v[2] > 1 && head.v[2] < -1 && foot.v[0] == 5);
    }
}

static void a_ladder_into_a_low_pipe_is_no_way_for_a_bot(void)
{
    Archive level = made_level();
    Starts starts = match();
    Json *surfaces;
    add_floor(&level, 0, 500, -500, 0, 0, DRY, 0);
    add_floor(&level, 0, 500, 0, 500, 300, DRY, 0);
    add_face(&level, 200, 0, 0, 300, 0, DRY, WALKED_WALL | WALKED_LADDER);
    Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
    /* A ceiling of 180 units over the upper floor, less than a fighter of 184.32. */
    PUSH(&solid, (Triangle){.corner = {{{-20, 9.6, 20}}, {{-20, 9.6, -30}}, {{40, 9.6, -30}}}});
    CHECK(triangle_normal(solid.items[solid.count - 1].corner).v[1] < 0);
    CHECK(ground_ladders(&solid)->count == 0 && count_of(&solid, SURFACE_CLIMB) == 2);
}

static void a_story_level_goes_on_over_its_ladders(void)
{
    for (int ladder = 0; ladder < 2; ladder++) {
        Archive level = made_level();
        Json *surfaces;
        size_t low = add_floor(&level, 0, 500, -500, 0, 0, DRY, 0), high = add_floor(&level, 0, 500, 0, 500, 300, DRY, 0);
        size_t face = add_face(&level, 200, 0, 0, 300, 0, DRY, ladder ? WALKED_WALL | WALKED_LADDER : WALKED_WALL);
        level.triangles[low].neighbour[0] = (int)face;
        level.triangles[face].neighbour[0] = (int)high;
        Starts starts = {0};
        PUSH(&starts, (Start){.at = {{250, 0, -250}}});
        Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
        CHECK(solid.count == (ladder ? 6 : 2));
    }
}

static void a_match_leaves_out_the_faces_that_one_falls_along(void)
{
    Archive level = made_level();
    Starts starts = match();
    Json *surfaces;
    add_floor(&level, 0, 500, -500, 0, 0, DRY, 0);
    add_face(&level, 200, 0, 0, 300, 0, DRY, WALKED_WALL);
    Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
    CHECK(solid.count == 2);
}

static void a_floor_that_hurts_lies_under_a_thin_layer(void)
{
    Archive level = made_level();
    Starts starts = match();
    Json *surfaces;
    add_floor(&level, 0, 500, 0, 500, 0, DRY, 0);
    add_floor(&level, 600, 900, 0, 500, 100, LAVA, 0);
    add_floor(&level, 1000, 1300, 0, 500, 100, LAVA, 0);
    Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
    CHECK(surfaces->count == SURFACES + 1 && count_of(&solid, SURFACES) == 4 && count_of(&solid, SURFACE_GROUND) == 2);
    CHECK(fabs(number_of(surfaces, SURFACES, "water_y") - 2.38) < 1e-9 && number_of(surfaces, SURFACES, "damage") == 5);
    /* The drawn lava is the floor of a pit, so the mesh gives none. */
    solid = ground_walked(&level, &starts, 1.5, TUROK2_METRES, &surfaces);
    CHECK(surfaces->count == SURFACES && solid.count == 2);
}

static void water_lies_once_over_each_place(void)
{
    Archive level = made_level();
    Starts starts = match();
    Json *surfaces;
    add_floor(&level, 0, 1000, 0, 1000, 0, POOL, WALKED_WET);
    add_floor(&level, 200, 400, 200, 400, 280, POOL, WALKED_WET);
    Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
    CHECK(count_of(&solid, SURFACES) == 2 && count_of(&solid, SURFACE_GROUND) == 2 && number_of(surfaces, SURFACES, "water_y") == 6);
    add_floor(&level, 900, 1500, 500, 900, 280, POOL, WALKED_WET);
    REFUSED("with a part of it", (void)ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces));
}

/* The flag without a water plane over the floor, at the floor and under it. */
static void a_wet_floor_with_no_water_over_it_is_dry(void)
{
    static const double floors[] = {WATER, WATER + 20};
    for (size_t i = 0; i < COUNT(floors); i++) {
        Archive level = made_level();
        Starts starts = match();
        Json *surfaces;
        add_floor(&level, 0, 500, 0, 500, floors[i], POOL, WALKED_WET);
        Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
        CHECK(surfaces->count == SURFACES && count_of(&solid, SURFACE_GROUND) == 2);
    }
}

static void a_ladder_out_of_deep_water_gets_a_ledge(void)
{
    Archive level = made_level();
    Starts starts = match();
    Json *surfaces;
    add_floor(&level, 0, 500, -500, 0, 0, POOL, WALKED_WET);
    add_floor(&level, 0, 500, 0, 500, 600, DRY, 0);
    add_face(&level, 200, 0, 295, 600, 0, DRY, WALKED_WALL | WALKED_LADDER);
    Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
    CHECK(solid.count == 10 && count_of(&solid, SURFACE_CLIMB) == 4);
    for (size_t i = 6; i < 8; i++) { /* the ladder goes on down to the ledge */
        const Vec *corner = solid.items[i].corner;
        double low = fmin(fmin(corner[0].v[1], corner[1].v[1]), corner[2].v[1]);
        CHECK(solid.items[i].surface == SURFACE_CLIMB && fabs(low - 5.59) < 1e-9 && triangle_normal(corner).v[2] > 0);
    }
    for (size_t i = 8; i < solid.count; i++) {
        const Vec *corner = solid.items[i].corner;
        CHECK(triangle_normal(corner).v[1] > 0 && fabs(corner[0].v[1] - 5.59) < 1e-9 && solid.items[i].surface == SURFACE_GROUND);
    }
    CHECK(ground_ladders(&solid)->count == 1);
}

static void a_flooded_room_ends_under_its_ceiling(void)
{
    static const double roofs[] = {6, 5.6, 12}; /* metres: at the water, in it just over a tunnel, and far over it */
    for (size_t i = 0; i < COUNT(roofs); i++) {
        Archive level = made_level();
        Starts starts = match();
        Json *surfaces;
        add_floor(&level, 0, 500, 0, 500, 0, POOL, WALKED_WET);
        Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
        PUSH(&solid, (Triangle){.corner = {{{-50, roofs[i], 50}}, {{-50, roofs[i], -50}}, {{100, roofs[i], -50}}}});
        PUSH(&solid, (Triangle){.corner = {{{-50, roofs[i], 50}}, {{100, roofs[i], -50}}, {{100, roofs[i], 50}}}});
        CHECK(triangle_normal(solid.items[2].corner).v[1] < 0);
        ground_sink(&solid, surfaces);
        bool full = i == 0;
        CHECK(solid.count == (full ? 6 : 4) && surfaces->count == (full ? SURFACES + 2 : SURFACES + 1));
        CHECK(!full || (solid.items[0].surface == SURFACES + 1 && fabs(number_of(surfaces, SURFACES + 1, "water_y") - 5.25) < 1e-9));
    }
}

static void an_arena_of_a_larger_size_grows_with_its_water_and_lava(void)
{
    static const double sizes[] = {1, 1.12, 1.22};
    for (size_t i = 0; i < COUNT(sizes); i++) {
        ArenaRow row = {.id = "made", .size = sizes[i]};
        Archive level = made_level();
        Starts starts = match();
        Json *surfaces;
        add_floor(&level, 0, 500, 0, 500, 100, LAVA, 0);
        add_floor(&level, 1000, 1500, 0, 500, 0, POOL, WALKED_WET);
        Triangles solid = ground_walked(&level, &starts, 0, arena_metres(&row), &surfaces);
        double high = -INFINITY, far = -INFINITY;
        for (size_t t = 0; t < solid.count; t++) {
            for (int k = 0; k < 3; k++) {
                high = fmax(high, solid.items[t].corner[k].v[1]);
                far = fmax(far, solid.items[t].corner[k].v[0]);
            }
        }
        CHECK(fabs(high - 2 * sizes[i]) < 1e-9 && fabs(far - 30 * sizes[i]) < 1e-9);
        CHECK(surfaces->count == SURFACES + 2 && fabs(number_of(surfaces, SURFACES, "water_y") - 2.38 * sizes[i]) < 1e-4);
        CHECK(fabs(number_of(surfaces, SURFACES + 1, "water_y") - 6 * sizes[i]) < 1e-4);
    }
    ArenaRow none = {.id = "made"};
    REFUSED("has no size", (void)arena_metres(&none));
    CHECK(arena_row("adia")->size == 1 && !arena_row("adia")->start);
}

static void a_row_starts_a_story_level_at_a_pickup(void)
{
    Archive level = made_level();
    Json *surfaces;
    add_floor(&level, 0, 500, 0, 500, 0, DRY, 0);
    add_floor(&level, 1000, 1500, 0, 500, 100, DRY, 0);
    PUSH(&level.pickups, (Thing){.at = {{100, 20, 100}}});
    PUSH(&level.pickups, (Thing){.at = {{1250, 130, 250}}});
    Starts starts = ground_pickup_start(&level, 1);
    CHECK(starts.count == 1 && !starts.source && starts.items[0].row == 1 && starts.items[0].at.v[1] == 100);
    Triangles solid = ground_walked(&level, &starts, 0, TUROK2_METRES, &surfaces);
    CHECK(solid.count == 2 && solid.items[0].corner[0].v[0] == 20);
    REFUSED("no pickup 2", (void)ground_pickup_start(&level, 2));
}

static void each_song_of_the_story_has_a_gain(void)
{
    for (int song = 1; song <= 6; song++) {
        size_t found = 0;
        for (size_t i = 0; i < TUROK2_SCORE.gain_count; i++) {
            found += TUROK2_SCORE.gains[i].song == song && TUROK2_SCORE.gains[i].gain > 0;
        }
        CHECK(found == 1);
    }
}

static void a_platform_says_how_it_moves(void)
{
    uint8_t *record = mem(120, 1);
    put_float_be(record + 0x40, 300);
    put_float_be(record + 0x4C, 45);
    put_float_be(record + 0x60, 15);
    Bytes records[] = {{record, 120}, {record, 72}};
    Cart cart = {.actors = {records, COUNT(records)}};
    Platform platform = cart_platform(&cart, 0);
    CHECK(platform.rise == 300 && platform.slide == 0 && platform.seconds == 3 && platform.rest[0] == 1 && platform.rest[1] == 0);
    REFUSED("holds 72 bytes", (void)cart_platform(&cart, 1));
}

TestList turok2_tests(void)
{
    static const Test tests[] = {
        {"a_ladder_of_the_mesh_is_climbed_and_a_leaning_one_too", a_ladder_of_the_mesh_is_climbed_and_a_leaning_one_too},
        {"a_ladder_into_a_low_pipe_is_no_way_for_a_bot", a_ladder_into_a_low_pipe_is_no_way_for_a_bot},
        {"a_story_level_goes_on_over_its_ladders", a_story_level_goes_on_over_its_ladders},
        {"a_match_leaves_out_the_faces_that_one_falls_along", a_match_leaves_out_the_faces_that_one_falls_along},
        {"a_floor_that_hurts_lies_under_a_thin_layer", a_floor_that_hurts_lies_under_a_thin_layer},
        {"water_lies_once_over_each_place", water_lies_once_over_each_place},
        {"a_wet_floor_with_no_water_over_it_is_dry", a_wet_floor_with_no_water_over_it_is_dry},
        {"a_ladder_out_of_deep_water_gets_a_ledge", a_ladder_out_of_deep_water_gets_a_ledge},
        {"a_flooded_room_ends_under_its_ceiling", a_flooded_room_ends_under_its_ceiling},
        {"an_arena_of_a_larger_size_grows_with_its_water_and_lava", an_arena_of_a_larger_size_grows_with_its_water_and_lava},
        {"a_row_starts_a_story_level_at_a_pickup", a_row_starts_a_story_level_at_a_pickup},
        {"each_song_of_the_story_has_a_gain", each_song_of_the_story_has_a_gain},
        {"a_platform_says_how_it_moves", a_platform_says_how_it_moves},
    };
    return (TestList){tests, COUNT(tests)};
}
