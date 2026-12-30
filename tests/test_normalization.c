/* The size of each source game, held against the constants that the converters use. */
#include <math.h>

#include "core/normalization.h"
#include "core/pickup.h"
#include "games/turok1/turok1.h"
#include "games/turok2/turok2.h"
#include "test.h"

static bool near(double a, double b) { return fabs(a - b) < 1e-9; }

/* The row of a game in a copy, to break it. */
static Json *row_of(Json *file, size_t number) { return json_get(file, "games")->items[number]; }

static void one_player_radius_gives_the_unit_of_each_game(void)
{
    const Json *file = normalization();
    CHECK(near(normalization_unit(file, "turok1"), 0.02));
    CHECK(near(normalization_unit(file, "turok2"), 0.01));
    CHECK(near(normalization_unit(file, "turok3"), 0.01));
    CHECK(near(normalization_unit(file, "ragewars"), 0.01));
}

static void the_converters_use_the_unit_with_its_gain(void)
{
    const Json *file = normalization();
    CHECK(near(normalization_level_unit(file, "turok1"), TUROK1_METRES));
    CHECK(near(normalization_level_unit(file, "turok2"), TUROK2_METRES));
    static const char *const turoks[] = {"turok1", "turok2", "turok3"};
    for (size_t i = 0; i < COUNT(turoks); i++) {
        CHECK(near(normalization_draw_scale(file, turoks[i], "pickup"), PICKUP_SCALE));
    }
}

/* The grenade of Turok 2 stores 10240, which is ten times the radius of a player. */
static void a_stored_splash_radius_becomes_metres(void)
{
    const Json *file = normalization();
    CHECK(near(normalization_splash_radius(file, "turok2", 10240), 4.096));
    REFUSED("nobody read the splash radius scale of turok3", (void)normalization_splash_radius(file, "turok3", 1));
}

static void a_fact_that_nobody_read_is_refused(void)
{
    Json *file = json_copy(normalization());
    json_set(row_of(file, 0), "player_collision_radius", json_null());
    normalization_check(file);
    REFUSED("nobody read the player radius of turok1", (void)normalization_unit(file, "turok1"));
    REFUSED("nobody read the draw scale held of turok1", (void)normalization_draw_scale(file, "turok1", "held"));
    REFUSED("no game doom", (void)normalization_unit(file, "doom"));
}

static void a_broken_file_is_refused(void)
{
    Json *file = json_copy(normalization());
    json_set(file, "schema", json_text("modinstaller.normalization/2"));
    REFUSED("schema", normalization_check(file));
    file = json_copy(normalization());
    json_set(row_of(file, 0), "player_collision_radius", json_int(0));
    REFUSED("player_collision_radius of turok1 is neither null nor above 0", normalization_check(file));
    file = json_copy(normalization());
    json_set(json_get(row_of(file, 1), "draw_scale"), "held", json_text("big"));
    REFUSED("held of turok2 is neither null nor above 0", normalization_check(file));
    file = json_copy(normalization());
    json_set(row_of(file, 1), "id", json_text("turok1"));
    REFUSED("lists turok1 twice", normalization_check(file));
    file = json_copy(normalization());
    json_set(json_get(row_of(file, 0), "lighting"), "fog", json_text("cloud"));
    REFUSED("fog", normalization_check(file));
    file = json_copy(normalization());
    json_drop(json_get(row_of(file, 0), "lighting"), "baked");
    REFUSED("baked is missing", normalization_check(file));
}

TestList normalization_tests(void)
{
    static const Test tests[] = {
        {"one_player_radius_gives_the_unit_of_each_game", one_player_radius_gives_the_unit_of_each_game},
        {"the_converters_use_the_unit_with_its_gain", the_converters_use_the_unit_with_its_gain},
        {"a_stored_splash_radius_becomes_metres", a_stored_splash_radius_becomes_metres},
        {"a_fact_that_nobody_read_is_refused", a_fact_that_nobody_read_is_refused},
        {"a_broken_file_is_refused", a_broken_file_is_refused},
    };
    return (TestList){tests, COUNT(tests)};
}
