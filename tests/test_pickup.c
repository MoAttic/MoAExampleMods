/* The pickups: made ones go through the writer, each broken document is refused, and the rows of the three games keep the rules. */
#include "core/later_pickup.h"
#include "core/schema.h"
#include "games/games.h"
#include "games/turok1/turok1.h"
#include "games/turok3/turok3.h"
#include "test.h"

static const char PATH[] = "data/demo/pickups.json";

static Json *made_sources(void)
{
    Json *out = json_list();
    json_push(out, JSON_NEW({"index", json_int(1)}));
    return out;
}

static CueSounds one_sound(Pack *pack, int64_t number)
{
    CueSounds out = {0};
    const char *path = text("audio/demo/%lld.wav", (long long)number);
    if (!pack_find(pack, path)) {
        pack_add(pack, path, bytes_text("sound"), made_sources());
    }
    PUSH(&out, (CueSound){.path = path});
    return out;
}

/* One face of one colour. */
static WeaponMesh made_mesh(const char *name)
{
    static const uint8_t green[4] = {40, 200, 90, 255};
    return weapon_bolt(name, green);
}

/* A pack with a health that the story and a match show in two ways, and a flag of a match alone. */
static Pack made_pack(const Source *source)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    LevelPictures pictures = {.pack = &pack};
    WeaponMesh small = made_mesh("small"), large = made_mesh("large");
    Json *sources = made_sources();
    const char *icon = "images/demo/hud_0503.png";
    pack_add(&pack, icon, bytes_text("picture"), made_sources());
    const char *story = pickup_model(&pack, &pictures, &small, 542, sources), *match = pickup_model(&pack, &pictures, &large, 547, sources);
    Pickups pickups = {0};
    PUSH(&pickups, (Pickup){"health_25", "health", {{.model = story, .icon = icon, .taken = 5001},
                                                     {.model = match, .spin = PICKUP_SPIN, .taken = 5001, .back = 806}}});
    PUSH(&pickups, (Pickup){"flag", "flag", {[PICKUP_MATCH] = {.model = match, .back = 806}}});
    pickups_write(&pack, &pickups, one_sound, sources);
    return pack;
}

static const Json *owner_named(const Json *table, const char *id)
{
    const Json *owners = json_get(table, "owners");
    for (size_t i = 0; i < owners->count; i++) {
        if (!strcmp(json_get_text(json_get(owners->items[i], "owner"), "id"), id)) {
            return owners->items[i];
        }
    }
    fail("no owner %s", id);
}

static void the_story_and_a_match_keep_their_own_looks(void)
{
    Source source = made_source();
    Pack pack = made_pack(&source);
    pickups_check(&pack);
    const Json *list = json_get(pack_json(&pack, PATH), "pickups"), *health = list->items[0], *flag = list->items[1];
    const Json *base = json_get(health, "base"), *match = json_get(health, "multiplayer");
    CHECK(list->count == 2 && !json_find(health, "singleplayer"));
    CHECK(!strcmp(json_get_text(base, "model"), "models/demo/pickup_0542.glb") && json_find(base, "icon"));
    CHECK(!strcmp(json_get_text(match, "model"), "models/demo/pickup_0547.glb") && !json_find(match, "icon"));
    CHECK(json_get_number(json_get(base, "animation"), "spin") == 0 && json_get_number(json_get(match, "animation"), "spin") == 75);
    CHECK(!strcmp(json_get_text(json_get(flag, "base"), "model"), "models/demo/pickup_0547.glb") && !json_find(flag, "multiplayer"));
}

static void each_look_answers_for_its_three_cues(void)
{
    Source source = made_source();
    Pack pack = made_pack(&source);
    const Json *table = pack_json(&pack, "data/demo/cues.json");
    CHECK(cues_owners(table, "pickup") == 3 && json_get(table, "cues")->count == 4);
    CHECK(json_get(owner_named(table, "health_25"), "missing")->count == 2);
    CHECK(json_get(owner_named(table, "health_25.multiplayer"), "missing")->count == 1);
    CHECK(json_get(owner_named(table, "flag"), "missing")->count == 2);
}

static void replace(Pack *pack, const char *path, const char *old, const char *new)
{
    Bytes data = pack_bytes(pack, path);
    const char *body = text("%.*s", (int)data.size, (const char *)data.data), *at = strstr(body, old);
    CHECK(at);
    if (at) {
        pack_find(pack, path)->data = bytes_text(text("%.*s%s%s", (int)(at - body), body, new, at + strlen(old)));
    }
}

static void a_broken_pickup_is_refused(void)
{
    static const char cues[] = "data/demo/cues.json";
    static const struct {
        const char *path, *old, *new, *why;
    } breaks[] = {
        {PATH, "pickup_0542.glb", "pickup_0001.glb", "which the pack does not hold"},
        {PATH, "hud_0503.png", "hud_0001.png", "which the pack does not hold"},
        {PATH, "\"role\": \"health\"", "\"role\": \"ammo\"", "does not fit the role ammo"},
        {PATH, "\"id\": \"flag\"", "\"id\": \"armor_1\"", "does not fit the role flag"},
        {PATH, "\"id\": \"flag\"", "\"id\": \"health_25\"", "stands twice"},
        {PATH, "\"bob_height\": 0", "\"bob_height\": 0.5", "rises in no time"},
        {PATH, "\"pulse\": 0", "\"pulse\": 0.5", "beats in no time"},
        {PATH, "\"pack\": \"demo\"", "\"pack\": \"other\"", "names another pack"},
        {PATH, "\"multiplayer\"", "\"singleplayer\"", "does not name the pickup health_25.singleplayer"},
        /* the first text that fits stands in a row of the table */
        {cues, "\"id\": \"flag\"", "\"id\": \"banner\"", "does not name the cue respawn of the pickup flag once"},
        {cues, "\"announce\"", "\"respawn\"", "does not name the cue announce of the pickup health_25 once"},
    };
    Source source = made_source();
    for (size_t i = 0; i < COUNT(breaks); i++) {
        Pack pack = made_pack(&source);
        replace(&pack, breaks[i].path, breaks[i].old, breaks[i].new);
        REFUSED(breaks[i].why, pickups_check(&pack));
    }
}

static void a_pickup_of_another_form_is_refused(void)
{
    static const struct {
        const char *old, *new, *why;
    } breaks[] = {
        {"motech.pickup/1", "motech.pickup/2", "not allowed"},
        {"\"base\"", "\"model_3p\"", "base is missing"},
        {"\"spin\": 75", "\"spin\": 900", "out of range"},
        {"\"spin\": 75", "\"spin\": 75, \"wobble\": 1", "wobble is not a known field"},
        {"\"scale\": 1", "\"scale\": 0", "out of range"},
        {"\"role\": \"flag\"", "\"role\": \"banner\"", "not allowed"},
        {"images/demo/", "models/demo/", "does not have the form"},
    };
    Source source = made_source();
    for (size_t i = 0; i < COUNT(breaks); i++) {
        Pack pack = made_pack(&source);
        schema_check_file(PATH, pack_bytes(&pack, PATH));
        replace(&pack, PATH, breaks[i].old, breaks[i].new);
        REFUSED(breaks[i].why, schema_check_file(PATH, pack_bytes(&pack, PATH)));
    }
}

/* Two tables of two strides in a made program. */
static void an_item_is_found_in_its_table_with_its_sounds(void)
{
    static const ItemTable tables[] = {{0x80000004, 12, 2}, {0x8000001C, 10, 1}};
    const ItemRules rules = {.program = 0x80000000, .tables = tables, .table_count = COUNT(tables)};
    static const unsigned items[][3] = {{2014, 550, 0xFFFF}, {2101, 550, 299}, {1722, 590, 0}};
    Buffer image = {0};
    put_zeros(&image, 4);
    for (size_t i = 0; i < COUNT(items); i++) {
        put_be32(&image, 0);
        for (size_t k = 0; k < 3; k++) {
            put_be16(&image, items[i][k]);
        }
        put_zeros(&image, i < 2 ? 2 : 0);
    }
    Source source = {.data = bytes_of(&image)};
    ItemFacts first = later_item(&source, &rules, 2014), second = later_item(&source, &rules, 2101), last = later_item(&source, &rules, 1722);
    CHECK(first.taken == 550 && first.span.start == 4 && first.span.end == 16);
    CHECK(second.taken == 550 && last.taken == 590 && last.span.start == 28 && last.span.end == 38);
    REFUSED("no table lists the item 7", (void)later_item(&source, &rules, 7));
}

typedef const PickupRow *(*PickupAt)(size_t index);
static const PickupAt GAMES[] = {turok1_pickup_at, turok2_pickup_at, turok3_pickup_at};

static const PickupRow *row_named(PickupAt at, const char *id)
{
    for (size_t i = 0; at(i); i++) {
        if (!strcmp(at(i)->id, id)) {
            return at(i);
        }
    }
    return nullptr;
}

/* What the arenas of a pack place has a look in each pack, or none of the three has the thing. */
static void each_game_dresses_what_an_arena_places(void)
{
    static const char *const placed[] = {"health_25", "ammo_bullets", "ammo_energy", "ammo_explosives", "health_2", "health_10",
                                         "health_10_alternate", "health_15", "health_50", "health_full", "health_ultra",
                                         "ammo_bullets_alternate", "ammo_energy_alternate", "ammo_explosives_alternate"};
    for (size_t g = 0; g < COUNT(GAMES); g++) {
        for (size_t i = 0; i < COUNT(placed); i++) {
            CHECK(row_named(GAMES[g], placed[i]));
        }
        for (size_t i = 0; GAMES[g](i); i++) {
            const PickupRow *row = GAMES[g](i);
            CHECK(row_named(GAMES[g], row->id) == row && strlen(row->id) < 49);
            CHECK(row->items[PICKUP_STORY].number || row->items[PICKUP_MATCH].number);
            CHECK(row->items[PICKUP_STORY].number != row->items[PICKUP_MATCH].number);
        }
    }
}

static void the_looks_of_a_match_are_those_of_the_cartridge(void)
{
    static const struct {
        PickupAt at;
        const char *id;
        int story, match;
    } want[] = {
        {turok1_pickup_at, "health_25", 402, 0},        {turok1_pickup_at, "health_ultra", 404, 0},
        {turok1_pickup_at, "armor_tek", 437, 0},        {turok2_pickup_at, "health_25", 1702, 1722},
        {turok2_pickup_at, "nuke_part", 4500, 0},       {turok2_pickup_at, "weapon_cerebral_bore", 2014, 2118},
        {turok2_pickup_at, "weapon_plasma_rifle", 2010, 2117}, {turok2_pickup_at, "weapon_assault_rifle", 0, 2116},
        {turok3_pickup_at, "health_25", 1702, 1722},    {turok3_pickup_at, "weapon_shotgun", 2014, 2104},
        {turok3_pickup_at, "invincibility", 0, 3037}, {turok3_pickup_at, "flag", 0, 3031},
        {turok3_pickup_at, "ammo_explosives", 2211, 2254},
    };
    static const size_t matches[] = {0, 11, 30};
    for (size_t i = 0; i < COUNT(want); i++) {
        const PickupRow *row = row_named(want[i].at, want[i].id);
        CHECK(row && row->items[PICKUP_STORY].number == want[i].story && row->items[PICKUP_MATCH].number == want[i].match);
    }
    for (size_t g = 0; g < COUNT(GAMES); g++) {
        size_t found = 0;
        for (size_t i = 0; GAMES[g](i); i++) {
            found += GAMES[g](i)->items[PICKUP_MATCH].number != 0;
        }
        CHECK(found == matches[g]);
    }
}

/* A face of a model with y up: the reader takes it as z up, and then it stands with its front to the same side. */
static void a_pickup_of_the_first_game_stands_up(void)
{
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    LevelPictures pictures = {.pack = &pack};
    Corner corners[] = {{.position = {{0, 0, 3}}, .normal = {{0, 0, 1}}}, {.position = {{1, 0, 3}}, .normal = {{0, 0, 1}}},
                        {.position = {{0, 2, 3}}, .normal = {{0, 0, 1}}}};
    Batch batch = {.skin = {.texture = NO_TEXTURE}, .colour = {9, 9, 9, 255}, .corners = corners, .corner_count = 3};
    Batches batches = {0};
    PUSH(&batch.faces, (Face){{0, 1, 2}});
    PUSH(&batches, batch);
    WeaponMesh mesh = weapon_mesh("face", &batches, nullptr, nullptr, 0, nullptr, 1, &pictures);
    turok1_stand(&mesh);
    const Batch *stood = &mesh.batches.items[0];
    const int *face = stood->faces.items[0].corner;
    CHECK(stood->corners[2].position.v[1] == 2 && stood->corners[2].position.v[2] == -3 && stood->corners[1].position.v[0] == 1);
    CHECK(stood->corners[0].normal.v[2] == -1 && face[0] == 0 && face[1] == 2 && face[2] == 1);
}

static void the_third_game_turns_its_items_in_a_match_alone(void)
{
    CHECK(turok3_turns(1705, false) && turok3_turns(1705, true));
    CHECK(!turok3_turns(2008, false) && !turok3_turns(1702, false));
    CHECK(turok3_turns(2102, true) && turok3_turns(1722, true) && turok3_turns(3036, true) && turok3_turns(2255, true));
    CHECK(!turok3_turns(2102, false) && !turok3_turns(3031, true) && !turok3_turns(3034, true));
}

TestList pickup_tests(void)
{
    static const Test tests[] = {
        {"the_story_and_a_match_keep_their_own_looks", the_story_and_a_match_keep_their_own_looks},
        {"each_look_answers_for_its_three_cues", each_look_answers_for_its_three_cues},
        {"a_broken_pickup_is_refused", a_broken_pickup_is_refused},
        {"a_pickup_of_another_form_is_refused", a_pickup_of_another_form_is_refused},
        {"an_item_is_found_in_its_table_with_its_sounds", an_item_is_found_in_its_table_with_its_sounds},
        {"each_game_dresses_what_an_arena_places", each_game_dresses_what_an_arena_places},
        {"the_looks_of_a_match_are_those_of_the_cartridge", the_looks_of_a_match_are_those_of_the_cartridge},
        {"a_pickup_of_the_first_game_stands_up", a_pickup_of_the_first_game_stands_up},
        {"the_third_game_turns_its_items_in_a_match_alone", the_third_game_turns_its_items_in_a_match_alone},
    };
    return (TestList){tests, COUNT(tests)};
}
