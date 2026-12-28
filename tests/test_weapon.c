/* The weapon export: a weapon made in code goes through the writer, and each broken document is refused. */
#include <math.h>

#include "core/files.h"
#include "core/later_weapon.h"
#include "test.h"

static Json *made_row(void) { return JSON_NEW({"index", json_int(1)}); }

static Batch made_quad(int joint, double y0, double y1, double z)
{
    Batch out = {.skin = {.texture = NO_TEXTURE}, .colour = {200, 100, 50, 255}, .corner_count = 4, .corners = mem(4, sizeof(Corner))};
    const double at[4][3] = {{-1, y0, z}, {1, y0, z}, {1, y1, z}, {-1, y1, z}};
    for (int i = 0; i < 4; i++) {
        out.corners[i] = (Corner){.joint = joint, .position = {{at[i][0], at[i][1], at[i][2]}}, .normal = {{0, 0, 1}}};
    }
    PUSH(&out.faces, (Face){{0, 1, 2}});
    PUSH(&out.faces, (Face){{0, 2, 3}});
    return out;
}

/* A hand on joint 0 near the eye and a barrel on joint 1 ahead of it, in a source that looks along -y with z up. */
static WeaponMesh made_view(LevelPictures *pictures)
{
    static const char *const joints[] = {"hand", "barrel"};
    static const int parents[] = {-1, 0};
    static const Place rest[] = {{{{0, 0, 0}}, {{0, 0, 0, 1}}}, {{{0, -10, 2}}, {{0, 0, 0, 1}}}};
    Batches batches = {0};
    PUSH(&batches, made_quad(0, -4, 0, 0));
    PUSH(&batches, made_quad(1, -30, 0, 0));
    return weapon_mesh("demo_1p", &batches, joints, parents, 2, rest, 0.1, pictures);
}

static CueSounds one_sound(Pack *pack, int64_t number)
{
    CueSounds out = {0};
    if (number == 404) { /* a number that plays nothing */
        return out;
    }
    const char *path = text("audio/demo/%lld.wav", (long long)number);
    if (!pack_find(pack, path)) {
        pack_add_from(pack, path, bytes_text("sound"), made_row());
    }
    PUSH(&out, (CueSound){.path = path});
    return out;
}

static const WeaponRow LAUNCHER = {
    .view = 1, .id = "launcher", .title = "Launcher", .slot = "heavy", .ammo = "own", .start = 2, .pickup = 3, .length = 0.8,
    .turn = {{0, 0, 0, 1}}, .grip = {{0.5, 0.5, 0.25}}, .hands = 1, .colour = {255, 128, 0}, .bot = {1, 50, 1, 0.5},
    .modes = {{.kind = "explosive", .trigger = "single", .factor = 2, .splash = 40, .splash_radius = 5, .range = 100, .flight_size = 0.5},
              {.kind = "hitscan", .trigger = "auto", .damage = 7, .interval = 0.1, .range = 90, .cost = 2}}};

static Weapon made_weapon(const WeaponRow *row, LevelPictures *pictures)
{
    static const char *const clips[] = {"idle", "raise", "lower", "fire", "alt_fire"};
    Weapon out = {.row = row, .view = made_view(pictures), .capacity = 9, .arms = {.joints = row->hands}, .eye = {{-0.2, -0.3, 0.4}},
                  .sources = json_list()};
    json_push(out.sources, made_row());
    for (size_t i = 0; i < COUNT(clips); i++) {
        Poses frames = {0};
        for (size_t f = 0; f < i + 2; f++) {
            Place *pose = mem(2, sizeof *pose);
            memcpy(pose, out.view.rest, 2 * sizeof *pose);
            PUSH(&frames, pose);
        }
        PUSH(&out.clips, (WeaponClip){clips[i], frames, 15});
    }
    out.shots[0] = (Shot){.damage = 25, .speed = 40, .gravity = 9, .life = 2, .interval = 0.5, .pellets = 1};
    PUSH(&out.cues, (WeaponCue){"fire", 5});
    PUSH(&out.cues, (WeaponCue){"explode", 6});
    PUSH(&out.cues, (WeaponCue){"raise", 404});
    return out;
}

/* A pack that lists one launcher. */
static Pack made_pack(const Source *source)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    LevelPictures pictures = {.pack = &pack};
    pack_add_from(&pack, "levels/demo/one/level.bin", bytes_text("level"), made_row());
    Arenas arenas = {0};
    PUSH(&arenas, (Arena){.id = "one", .title = "One", .level = "levels/demo/one/level.bin"});
    catalog_add(&pack, "rompack", "Demo", nullptr, 0, &arenas);
    Weapon weapon = made_weapon(&LAUNCHER, &pictures);
    WeaponEntries entries = {0};
    PUSH(&entries, weapon_write(&pack, &pictures, &weapon, one_sound));
    catalog_add_weapons(&pack, &entries);
    return pack;
}

static const Json *clip_named(const Json *weapon, const char *name)
{
    const Json *clips = json_get(json_get(weapon, "clips_1p"), "clips");
    for (size_t i = 0; i < clips->count; i++) {
        if (!strcmp(json_get_text(clips->items[i], "name"), name)) {
            return clips->items[i];
        }
    }
    return nullptr;
}

static void a_weapon_goes_into_the_pack_with_all_its_files(void)
{
    Source source = made_source();
    Pack pack = made_pack(&source);
    catalog_check(&pack);
    const Json *entry = json_get(pack_json(&pack, "data/demo/pack.json"), "weapons")->items[0];
    CHECK(entry->count == 4 && !strcmp(json_get_text(entry, "weapon"), "data/demo/launcher/weapon.json"));
    const Json *weapon = pack_json(&pack, "data/demo/launcher/weapon.json"), *ammo = json_get(weapon, "ammo");
    CHECK(json_number(json_get(json_get(weapon, "rig_1p"), "position")->items[1]) == -0.3);
    CHECK(json_get_int(ammo, "capacity") == 9 && json_get_int(ammo, "magazine") == 0);
    const Json *mode = json_get(weapon, "modes")->items[0], *second = json_get(weapon, "modes")->items[1];
    CHECK(json_get_number(mode, "damage") == 50 && json_get_number(mode, "interval") == 0.5 && json_get_int(mode, "cost") == 1);
    CHECK(json_get_number(json_get(mode, "projectile"), "speed") == 40);
    CHECK(json_get_number(second, "damage") == 7 && !json_find(second, "projectile") && json_get_int(second, "cost") == 2);
    CHECK(pack_find(&pack, "images/demo/launcher.png") && pack_find(&pack, "models/demo/launcher_1p.glb"));
}

static void a_missing_reload_shows_the_keys_of_idle(void)
{
    Source source = made_source();
    Pack pack = made_pack(&source);
    const Json *weapon = pack_json(&pack, "data/demo/launcher/weapon.json");
    const Json *idle = clip_named(weapon, "idle"), *reload = clip_named(weapon, "reload"), *raise = clip_named(weapon, "raise");
    CHECK(json_get_int(idle, "offset") == 16 && json_get(idle, "loop")->truth);
    CHECK(json_get_int(reload, "offset") == 16 && json_get_int(reload, "frames") == json_get_int(idle, "frames"));
    CHECK(json_get_int(raise, "offset") == 16 + 2 * 2 * 28 && !json_get(raise, "loop")->truth && !clip_named(weapon, "charge"));
    Bytes keys = pack_bytes(&pack, "data/demo/launcher/clips.bin");
    CHECK(keys.size == 16 + (2 + 3 + 4 + 5 + 6) * 2 * 28 && le32(keys, 8) == 2);
}

static void a_cue_without_a_sound_is_missing(void)
{
    Source source = made_source();
    Pack pack = made_pack(&source);
    const Json *table = pack_json(&pack, "data/demo/cue-table.json"), *owner = json_get(table, "owners")->items[0];
    CHECK(!strcmp(json_get_text(json_get(owner, "owner"), "kind"), "weapon"));
    CHECK(json_get(table, "cues")->count == 2 && json_get(owner, "missing")->count == 10);
    LevelPictures pictures = {.pack = &pack};
    Weapon weapon = made_weapon(&LAUNCHER, &pictures);
    CueWishes wishes = {0};
    PUSH(&wishes, (CueWish){"footstep", 1});
    REFUSED("no weapon has", cues_add(&pack, JSON_NEW({"kind", json_text("weapon")}, {"id", json_text("other")}), &wishes, one_sound,
                                      weapon.sources));
}

/* The barrel points along +z of the model, the hand is no part of it, and the held model lies with its grip on the origin. */
static void the_barrel_and_the_grip_stand_where_the_contract_wants_them(void)
{
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    LevelPictures pictures = {.pack = &pack};
    WeaponMesh view = made_view(&pictures);
    const WeaponArms hand = {.joints = 1}, both = {.joints = 3};
    WeaponTip tip = weapon_tip(&view, &hand);
    CHECK(tip.joint == 1 && fabs(tip.at.v[2] - 4) < 1e-9 && fabs(tip.at.v[1] - 0.2) < 1e-9);
    WeaponMesh held = weapon_still(&view, &hand);
    Vec low, high;
    CHECK(held.batches.count == 1 && !held.joint_count);
    weapon_settle(&held, NO_TURN, 0.8, (Vec){{0.5, 0.5, 0.25}});
    weapon_box(&held, &low, &high);
    CHECK(fabs(high.v[2] - low.v[2] - 0.8) < 1e-9 && fabs(low.v[2] + 0.2) < 1e-9 && fabs(low.v[0] + high.v[0]) < 1e-9);
    REFUSED("draws nothing", (void)weapon_still(&view, &both));
    /* the same hand by the number of its picture, and a clear beam that no list names */
    static const int skin[] = {7};
    const WeaponArms painted = {.pictures = skin, .picture_count = 1};
    view.batches.items[0].skin.texture = 7;
    CHECK(weapon_still(&view, &painted).batches.count == 1 && weapon_tip(&view, &painted).joint == 1);
    view.batches.items[1].colour[3] = 100;
    CHECK(weapon_tip(&view, nullptr).joint == 1);
    REFUSED("draws nothing", (void)weapon_still(&view, &painted));
    ModeRow mode = {.flight_size = 0.5};
    CHECK(weapon_flight_length(&mode) == 1);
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

static void a_broken_weapon_is_refused(void)
{
    static const char path[] = "data/demo/launcher/weapon.json";
    static const struct {
        const char *old, *new, *why;
    } breaks[] = {
        {"\"trigger\": \"single\"", "\"trigger\": \"charge\"", "windup does not fit"},
        {"\"kind\": \"explosive\"", "\"kind\": \"hitscan\"", "does not fit its projectile"},
        {"\"kind\": \"explosive\"", "\"kind\": \"homing\"", "only a homing shot turns"},
        {"\"class\": \"own\"", "\"class\": \"bullets\"", "does not fit its capacity"},
        {"\"id\": \"launcher\"", "\"id\": \"other\"", "holds the weapon other"},
        {"models/demo/launcher.glb", "models/demo/absent.glb", "does not hold"},
        {"\"name\": \"reload\"", "\"name\": \"charge\"", "0 clips reload"},
    };
    Source source = made_source();
    for (size_t i = 0; i < COUNT(breaks); i++) {
        Pack pack = made_pack(&source);
        replace(&pack, path, breaks[i].old, breaks[i].new);
        REFUSED(breaks[i].why, catalog_check(&pack));
    }
}

/* A frame of one block, 4 by 2, once with colours and once as light alone. */
static void a_hud_picture_keeps_its_colours_and_its_light(void)
{
    for (int plain_light = 0; plain_light < 2; plain_light++) {
        Buffer set = {0};
        put_be16(&set, 1);
        put_be16(&set, 150);
        put_be32(&set, 0);
        put_be32(&set, 16);
        put_u8(&set, (unsigned)plain_light);
        put_zeros(&set, 3);
        const unsigned head[] = {1, 1, 4, 2};
        for (size_t i = 0; i < COUNT(head); i++) {
            put_be16(&set, head[i]);
        }
        put_be32(&set, 4);
        put_be32(&set, 2);
        for (size_t i = 0; !plain_light && i < 8; i++) {
            put_be16(&set, 0xF800);
        }
        for (size_t i = 0; i < 4; i++) {
            put_u8(&set, 0x0F);
        }
        Picture picture = png_read(later_hud(bytes_of(&set)));
        CHECK(picture.width == 4 && picture.height == 2 && picture.rgba[3] == 0 && picture.rgba[7] == 255);
        CHECK(picture.rgba[4] == 255 && picture.rgba[5] == (plain_light ? 255 : 0));
    }
}

TestList weapon_tests(void)
{
    static const Test tests[] = {
        {"a_weapon_goes_into_the_pack_with_all_its_files", a_weapon_goes_into_the_pack_with_all_its_files},
        {"a_missing_reload_shows_the_keys_of_idle", a_missing_reload_shows_the_keys_of_idle},
        {"a_cue_without_a_sound_is_missing", a_cue_without_a_sound_is_missing},
        {"the_barrel_and_the_grip_stand_where_the_contract_wants_them", the_barrel_and_the_grip_stand_where_the_contract_wants_them},
        {"a_broken_weapon_is_refused", a_broken_weapon_is_refused},
        {"a_hud_picture_keeps_its_colours_and_its_light", a_hud_picture_keeps_its_colours_and_its_light},
    };
    return (TestList){tests, COUNT(tests)};
}
