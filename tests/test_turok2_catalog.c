/* The catalog of the second game that the installer holds, and what a converter takes from it. */
#include "core/assets.h"
#include "games/turok2/turok2.h"
#include "test.h"

static const Json *shipped(void) { return turok2_catalog(TUROK2.sha256); }

static void another_schema_and_another_cartridge_are_refused(void)
{
    Json *old = json_copy(shipped());
    json_set(old, "schema", json_text("modinstaller.turok2-catalog/2"));
    REFUSED("is not modinstaller.turok2-catalog/1", turok2_catalog_check(old, TUROK2.sha256));
    json_drop(old, "schema");
    REFUSED("is not modinstaller.turok2-catalog/1", turok2_catalog_check(old, TUROK2.sha256));
    Json *short_of = json_copy(shipped());
    json_drop(short_of, "bosses");
    REFUSED("bosses is missing", turok2_catalog_check(short_of, TUROK2.sha256));
    REFUSED("another cartridge", (void)turok2_catalog("0000000000000000000000000000000000000000000000000000000000000000"));
}

static void each_boss_has_its_phases_and_weak_points(void)
{
    static const struct {
        const char *name;
        size_t phases, weak_points;
    } bosses[] = {{"Blind One", 7, 4}, {"Queen", 7, 4}, {"Mother", 3, 9}, {"Primagen", 3, 7}};
    const Json *found = json_get(shipped(), "bosses");
    CHECK(found->count == COUNT(bosses));
    for (size_t i = 0; i < COUNT(bosses); i++) {
        CHECK(!strcmp(json_get_text(found->items[i], "name"), bosses[i].name));
        CHECK(json_get(found->items[i], "phases")->count == bosses[i].phases);
        CHECK(json_get(found->items[i], "weak_points")->count == bosses[i].weak_points);
    }
}

static void the_joints_of_a_fighter_scale_its_damage(void)
{
    const Json *scales = json_get(shipped(), "joint_damage_scales");
    CHECK(scales->count == 24 && json_number(scales->items[0]) == 1 && json_number(scales->items[13]) == 10 &&
          json_number(scales->items[8]) == 0.25);
}

/* The key of the cue of an overlay, or 0 when the overlay has no such cue. */
static int64_t cue_key(const Json *overlay, const char *cue)
{
    const Json *cues = json_get(overlay, "cues");
    for (size_t i = 0; i < cues->count; i++) {
        if (!strcmp(json_get_text(cues->items[i], "cue"), cue)) {
            return json_get_int(json_get(cues->items[i], "source"), "key");
        }
    }
    return 0;
}

static void the_voices_of_the_fighters_are_those_of_the_catalog(void)
{
    const Json *lines = json_get(shipped(), "shared_lines"), *characters = json_get(shipped(), "characters");
    size_t count;
    const FighterRow *roster = turok2_roster(&count);
    CHECK(characters->count == count);
    for (size_t i = 0; i < count; i++) {
        const Json *overlay = asset_json(text("overlays/turok2/audio/%s.json", roster[i].id));
        const Json *select = json_get(characters->items[i], "select_line");
        CHECK(cue_key(overlay, "select") == (select->kind == JSON_NULL ? 0 : select->whole));
        /* a fighter with a movement line of its own, which is Adon alone, was given it for pain by hand */
        int64_t movement = json_get_int(characters->items[i], "movement_line");
        int64_t shared = json_get_int(characters->items[0], "movement_line");
        CHECK(cue_key(overlay, "pain") == (movement == shared ? json_get_int(lines, "story_pain") : movement));
        /* the death of the story, whose clips the catalog does not hold, and for Adon the third line of her own */
        CHECK(cue_key(overlay, "death") == (movement == shared ? 15032 : movement + 1));
    }
}

static void no_match_arena_holds_a_path(void)
{
    const Json *arenas = json_get(shipped(), "arenas");
    size_t matches = 0, with_paths = 0;
    for (size_t i = 0; i < arenas->count; i++) {
        bool match = !strcmp(json_get_text(arenas->items[i], "group"), "multiplayer");
        matches += match;
        with_paths += json_get_int(arenas->items[i], "nav_paths") > 0;
        CHECK(!match || !json_get_int(arenas->items[i], "nav_paths"));
    }
    CHECK(matches == 19 && with_paths == 57);
    for (size_t archive = 136; archive <= 154; archive++) {
        turok2_catalog_arena(shipped(), archive);
    }
    REFUSED("no match arena 1", turok2_catalog_arena(shipped(), 1));
}

static void seven_weapons_have_no_decoded_damage(void)
{
    static const size_t undecoded[] = {6, 7, 13, 21, 22, 23, 25};
    const Json *weapons = json_get(shipped(), "weapons");
    size_t found = 0;
    for (size_t i = 0; i < weapons->count; i++) {
        if (json_get(weapons->items[i], "damage")->kind == JSON_NULL) {
            CHECK(found < COUNT(undecoded) && undecoded[found] == i);
            found++;
        }
    }
    CHECK(found == COUNT(undecoded));
}

static void a_row_takes_its_model_and_the_time_of_a_shot(void)
{
    const Json *weapons = json_get(shipped(), "weapons");
    const WeaponRow pistol = {.id = "pistol", .modes = {{.kind = "hitscan", .factor = 3}}};
    WeaponRow timed = turok2_weapon_row(&pistol, weapons->items[4]);
    CHECK(timed.view == 1205 && timed.modes[0].interval == 0.4);
    const WeaponRow bow = {.id = "bow", .modes = {{.kind = "projectile"}}};
    CHECK(turok2_weapon_row(&bow, weapons->items[2]).modes[0].interval == 0);
    const WeaponRow flame = {.id = "flame", .modes = {{.kind = "beam", .interval = 0.08}}};
    CHECK(turok2_weapon_row(&flame, weapons->items[20]).modes[0].interval == 0.08);
    const WeaponRow twice = {.id = "twice", .modes = {{.kind = "hitscan", .interval = 1}}};
    REFUSED("no row does", (void)turok2_weapon_row(&twice, weapons->items[4]));
    const WeaponRow nuke = {.id = "nuke", .modes = {{.kind = "explosive", .factor = 2}}};
    REFUSED("not decoded", (void)turok2_weapon_row(&nuke, weapons->items[22]));
}

TestList turok2_catalog_tests(void)
{
    static const Test tests[] = {
        {"another_schema_and_another_cartridge_are_refused", another_schema_and_another_cartridge_are_refused},
        {"each_boss_has_its_phases_and_weak_points", each_boss_has_its_phases_and_weak_points},
        {"the_joints_of_a_fighter_scale_its_damage", the_joints_of_a_fighter_scale_its_damage},
        {"the_voices_of_the_fighters_are_those_of_the_catalog", the_voices_of_the_fighters_are_those_of_the_catalog},
        {"no_match_arena_holds_a_path", no_match_arena_holds_a_path},
        {"seven_weapons_have_no_decoded_damage", seven_weapons_have_no_decoded_damage},
        {"a_row_takes_its_model_and_the_time_of_a_shot", a_row_takes_its_model_and_the_time_of_a_shot},
    };
    return (TestList){tests, COUNT(tests)};
}
