/* What a pack of a default build holds: the fighters of the three Turok games, Carl Johnson and Big Smoke, and nothing else. A build with
 * items adds the weapons and the pickup looks, and one with maps the arenas. */
#include "core/pack.h"
#include "games/games.h"
#include "games/turok2/turok2.h"
#include "test.h"

/* Checks that a list is exactly the words of a text, in its order. */
static bool is_exactly(const char *const *ids, size_t count, const char *words)
{
    const char *joined = "";
    for (size_t i = 0; i < count; i++) {
        joined = text("%s%s%s", joined, i ? " " : "", ids[i]);
    }
    if (strcmp(joined, words)) {
        printf("the list is: %s\n", joined);
        return false;
    }
    return true;
}

static void the_packs_hold_exactly_the_allowed_fighters(void)
{
    const char *ids[64];
    size_t count = 0;
    while (turok1_fighter_at(count)) {
        ids[count] = turok1_fighter_at(count);
        count++;
    }
    CHECK(is_exactly(ids, count, "turok campaigner longhunter soldier"));
    const FighterRow *roster = turok2_roster(&count);
    for (size_t i = 0; i < count; i++) {
        ids[i] = roster[i].id;
    }
    CHECK(is_exactly(ids, count, "turok adon gant flesh_eater purr_lin end_trail fireborn iggy campaigner telset"));
    CHECK(is_exactly(GTASA_FIGHTER_IDS, GTASA_FIGHTERS, "cj big_smoke"));
}

typedef const WeaponRow *(*WeaponAt)(size_t index);

static bool holds_exactly(WeaponAt at, const char *words)
{
    const char *ids[64];
    size_t count = 0;
    while (at(count)) {
        ids[count] = at(count)->id;
        count++;
    }
    return is_exactly(ids, count, words);
}

static void the_packs_hold_exactly_the_allowed_weapons(void)
{
    CHECK(holds_exactly(turok1_weapon_at, "knife bow tek_bow pistol assault_rifle pulse_rifle shotgun auto_shotgun minigun grenade_launcher "
                        "alien_weapon quad_rocket_launcher shockwave fusion_cannon chronoscepter"));
    CHECK(holds_exactly(turok2_weapon_at, "talon war_blade bow tek_bow pistol mag_60 tranquilizer charge_dart_rifle shotgun shredder "
                        "plasma_rifle firestorm_cannon sunfire_pod cerebral_bore pfm_layer grenade_launcher scorpion_launcher "
                        "harpoon_gun torpedo_launcher flame_thrower razor_wind nuke flare_gun crossbow assault_rifle "
                        "raptor_claw"));
    CHECK(holds_exactly(turok3_weapon_at, "tomahawk razor_wind blade spear bow storm_bow tek_bow pistol mag_60 silenced_pistol assault_rifle "
                        "firestorm_cannon sniper_rifle shotgun fireswarm shredder vampire_gun grenade_launcher rpg "
                        "napalm_cannon cerebral_bore cerebral_burst cerebral_possessor psg claw"));
}

static Pack made_pack(const Source *source, const char *arenas, const char *weapons)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    Json *row = JSON_NEW({"made", json_text("test")});
    PUSH(&pack, (PackFile){"data/demo/pack.json", bytes_text(text("{\"content\": {\"arenas\": [%s], \"weapons\": [%s]}}", arenas, weapons)), json_list()});
    PUSH(&pack, (PackFile){"models/demo/a.glb", bytes_text("fighter"), row});
    return pack;
}

static void a_default_build_refuses_every_file_of_a_map(void)
{
    static const char *const map[] = {"levels/demo/one/level.glb", "music/demo/a.mid", "data/demo/music.bin"};
    Source source = made_source();
    Pack fighters = made_pack(&source, "", "");
    pack_check_scope(&fighters);
    for (size_t i = 0; i < COUNT(map); i++) {
        Pack pack = made_pack(&source, "", "");
        PUSH(&pack, (PackFile){map[i], bytes_text("map"), json_list()});
#if MODINSTALLER_MAPS
        pack_check_scope(&pack);
#else
        REFUSED("belongs to a map", pack_check_scope(&pack));
#endif
    }
    Pack listed = made_pack(&source, "{\"id\": \"one\"}", "");
#if MODINSTALLER_MAPS
    pack_check_scope(&listed);
#else
    REFUSED("lists an arena", pack_check_scope(&listed));
#endif
}

static void a_default_build_refuses_every_weapon_and_pickup(void)
{
    static const char *const items[] = {"data/demo/pickups.json", "data/demo/bow/weapon.json"};
    Source source = made_source();
    for (size_t i = 0; i < COUNT(items); i++) {
        Pack pack = made_pack(&source, "", "");
        PUSH(&pack, (PackFile){items[i], bytes_text("item"), json_list()});
#if MODINSTALLER_ITEMS
        pack_check_scope(&pack);
#else
        REFUSED("belongs to a weapon or a pickup", pack_check_scope(&pack));
#endif
    }
    Pack listed = made_pack(&source, "", "{\"id\": \"bow\"}");
#if MODINSTALLER_ITEMS
    pack_check_scope(&listed);
#else
    REFUSED("lists a weapon", pack_check_scope(&listed));
#endif
}

#define TEST(name) {#name, name}
TestList scope_tests(void)
{
    static const Test tests[] = {TEST(the_packs_hold_exactly_the_allowed_fighters), TEST(the_packs_hold_exactly_the_allowed_weapons),
                                 TEST(a_default_build_refuses_every_file_of_a_map),
                                 TEST(a_default_build_refuses_every_weapon_and_pickup)};
    return (TestList){tests, COUNT(tests)};
}
