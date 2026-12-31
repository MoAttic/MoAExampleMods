/* The facts of each source game, held against the constants that the converters use. */
#include <math.h>

#include "core/n64audio.h"
#include "core/normalization.h"
#include "core/pickup.h"
#include "games/turok1/turok1.h"
#include "games/turok2/turok2.h"
#include "test.h"

static const char *const TUROKS[] = {"turok1", "turok2", "turok3"};

static bool near(double a, double b) { return fabs(a - b) < 1e-9; }

/* A copy of the file down to its last value, to break it. json_copy shares what lies deeper. */
static Json *whole_copy(void) { return json_read(json_write(normalization(), true), "copy"); }

static Json *row_of(Json *file, size_t number) { return json_get(file, "games")->items[number]; }

/* The three Turok games and Rage Wars share an engine, whose player has one collision radius at the true size. */
static void one_engine_has_one_player_radius(void)
{
    static const char *const family[] = {"turok1", "turok2", "turok3", "ragewars"};
    const Json *file = normalization();
    for (size_t i = 0; i < COUNT(family); i++) {
        CHECK(near(normalization_fact(file, family[i], "body", "player_radius") * normalization_unit(file, family[i]), 0.4096));
    }
    CHECK(near(normalization_unit(file, "timesplitters"), 1));
}

static void the_converters_use_the_facts_of_the_file(void)
{
    const Json *file = normalization();
    CHECK(near(normalization_level_unit(file, "turok1"), TUROK1_METRES));
    CHECK(near(normalization_level_unit(file, "turok2"), TUROK2_METRES));
    for (size_t i = 0; i < COUNT(TUROKS); i++) {
        CHECK(near(normalization_fact(file, TUROKS[i], "draw_scale", "pickup"), PICKUP_SCALE));
        CHECK(near(normalization_fact(file, TUROKS[i], "motion", "pickup_spin"), PICKUP_SPIN));
        CHECK(near(normalization_fact(file, TUROKS[i], "sound", "sample_rate"), SYNTH_RATE));
    }
}

/* A level of each game leaves a hero as much room as one of Rage Wars does: he is as wide there, and within 4 percent as tall. */
static void a_hero_fills_a_level_as_one_of_rage_wars_does(void)
{
    const Json *file = normalization();
    double unit = normalization_level_unit(file, "ragewars");
    double wide = unit * normalization_fact(file, "ragewars", "body", "player_radius");
    double tall = unit * normalization_fact(file, "ragewars", "body", "player_height");
    CHECK(near(wide, 0.8192) && near(tall, 3.6864));
    for (size_t i = 0; i < COUNT(TUROKS); i++) {
        double metres = normalization_level_unit(file, TUROKS[i]);
        CHECK(near(metres * normalization_fact(file, TUROKS[i], "body", "player_radius"), wide));
        CHECK(fabs(metres * normalization_fact(file, TUROKS[i], "body", "player_height") / tall - 1) < 0.04);
    }
}

/* The later games of the engine keep a falloff for each effect and end it where MonkeyWars does. The others take one word for all. */
static void an_effect_is_heard_as_far_as_in_its_game(void)
{
    static const char *const recorded[] = {"turok2", "turok3", "ragewars"}, *const shared[] = {"turok1", "gtasa"};
    const Json *file = normalization();
    for (size_t i = 0; i < COUNT(recorded); i++) {
        CHECK(near(normalization_hearing_range(file, recorded[i]), 61.44));
        CHECK(near(normalization_fact(file, recorded[i], "sound", "full_volume"), 32000));
        REFUSED("share no falloff: record", (void)normalization_falloff(file, recorded[i]));
    }
    for (size_t i = 0; i < COUNT(shared); i++) {
        CHECK(!strcmp(normalization_falloff(file, shared[i]), "plain"));
    }
    REFUSED("share no falloff: unproven", (void)normalization_falloff(file, "timesplitters"));
    REFUSED("nobody read the hearing_range of turok1", (void)normalization_hearing_range(file, "turok1"));
}

static void a_hurt_takes_the_same_share_of_health(void)
{
    const Json *file = normalization();
    CHECK(near(normalization_damage(file, "turok2", 7), 7));
    CHECK(near(normalization_damage(file, "timesplitters", 0.25), 25));
    REFUSED("nobody read the player_health of turok3", (void)normalization_damage(file, "turok3", 1));
}

/* The grenade of Turok 2 stores 10240, which is ten times the radius of a player. */
static void a_stored_splash_radius_becomes_metres(void)
{
    const Json *file = normalization();
    CHECK(near(normalization_splash_radius(file, "turok2", 10240), 4.096));
    REFUSED("nobody read the splash_radius_scale of turok3", (void)normalization_splash_radius(file, "turok3", 1));
}

static void a_fact_that_nobody_read_is_refused(void)
{
    const Json *file = normalization();
    REFUSED("nobody read the held of turok1", (void)normalization_fact(file, "turok1", "draw_scale", "held"));
    REFUSED("no game doom", (void)normalization_unit(file, "doom"));
}

static void a_broken_file_is_refused(void)
{
    Json *file = whole_copy();
    json_set(file, "schema", json_text("modinstaller.normalization/2"));
    REFUSED("schema", normalization_check(file));
    file = whole_copy();
    json_set(row_of(file, 0), "metres_per_unit", json_float(0.04));
    REFUSED("the hero of turok1 stands 3.56 m tall", normalization_check(file));
    file = whole_copy();
    json_set(json_get(row_of(file, 1), "sound"), "sample_rate", json_text("fast"));
    REFUSED("sample_rate of turok2 is neither null nor above 0", normalization_check(file));
    file = whole_copy();
    json_set(row_of(file, 1), "id", json_text("turok1"));
    REFUSED("lists turok1 twice", normalization_check(file));
    file = whole_copy();
    json_set(json_get(row_of(file, 0), "lighting"), "fog", json_text("cloud"));
    REFUSED("fog", normalization_check(file));
    file = whole_copy();
    json_drop(json_get(row_of(file, 0), "combat"), "hit_zones");
    REFUSED("hit_zones is missing", normalization_check(file));
    file = whole_copy();
    json_set(json_get(row_of(file, 1), "sound"), "hearing_range", json_int(2048));
    REFUSED("an effect of turok2 is heard 40.96 m far", normalization_check(file));
    file = whole_copy();
    json_drop(json_get(file, "loudness_dbfs"), "pickup");
    REFUSED("pickup is missing", normalization_check(file));
}

TestList normalization_tests(void)
{
    static const Test tests[] = {
        {"one_engine_has_one_player_radius", one_engine_has_one_player_radius},
        {"the_converters_use_the_facts_of_the_file", the_converters_use_the_facts_of_the_file},
        {"a_hero_fills_a_level_as_one_of_rage_wars_does", a_hero_fills_a_level_as_one_of_rage_wars_does},
        {"an_effect_is_heard_as_far_as_in_its_game", an_effect_is_heard_as_far_as_in_its_game},
        {"a_hurt_takes_the_same_share_of_health", a_hurt_takes_the_same_share_of_health},
        {"a_stored_splash_radius_becomes_metres", a_stored_splash_radius_becomes_metres},
        {"a_fact_that_nobody_read_is_refused", a_fact_that_nobody_read_is_refused},
        {"a_broken_file_is_refused", a_broken_file_is_refused},
    };
    return (TestList){tests, COUNT(tests)};
}
