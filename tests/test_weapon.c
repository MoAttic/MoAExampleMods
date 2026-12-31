/* The weapon export: a weapon made in code goes through the writer, and each broken document is refused. */
#include <math.h>

#include "core/ammo_pool.h"
#include "core/audit.h"
#include "core/collision.h"
#include "core/files.h"
#include "core/later_weapon.h"
#include "core/schema.h"
#include "games/games.h"
#include "games/turok1/turok1.h"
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
    return weapon_mesh("demo_high", &batches, joints, parents, 2, rest, 0.1, pictures);
}

static CueSounds one_sound(Pack *pack, int64_t number)
{
    CueSounds out = {0};
    if (number == 404) { /* a number that plays nothing */
        return out;
    }
    (void)pack;
    static const double level[1] = {1000};
    Json *sources = json_list();
    json_push(sources, made_row());
    PUSH(&out, (CueSound){.name = text("%lld", (long long)number), .samples = level, .count = 1, .rate = 22050,
                          .sources = sources, .falloff = "plain"});
    return out;
}

static const WeaponRow LAUNCHER = {
    .view = 1, .id = "launcher", .title = "Launcher", .pool = "super", .group = "super", .second_button = "mode_swap",
    .length = 0.8,
    .turn = {{0, 0, 0, 1}}, .grip = {{0.5, 0.5, 0.25}}, .hands = 1, .colour = {255, 128, 0}, .bot = {1, 50, 1, 0.5},
    .modes = {{.kind = "explosive", .trigger = "single", .factor = 2, .splash = 40, .splash_radius = 5, .range = 100, .flight_size = 0.5},
              {.kind = "hitscan", .trigger = "auto", .damage = 7, .interval = 0.1, .range = 90, .cost = 2}}};

static Weapon made_weapon(const WeaponRow *row, LevelPictures *pictures)
{
    static const char *const clips[] = {"idle", "raise", "lower", "fire", "alt_fire"};
    Weapon out = {.row = row, .view = made_view(pictures), .arms = {.joints = row->hands}, .eye = {{-0.2, -0.3, 0.4}},
                  .sources = json_list()};
    json_push(out.sources, made_row());
    if (row->view == 2) { /* a source with a second model, which has one joint and shorter clips */
        static const char *const joints[] = {"hand"};
        static const int parents[] = {-1};
        static const Place rest[] = {{{{0, 0, 0}}, {{0, 0, 0, 1}}}};
        Batches batches = {0};
        PUSH(&batches, made_quad(0, -30, 0, 0));
        out.low = weapon_mesh("demo_low", &batches, joints, parents, 1, rest, 0.1, pictures);
        for (size_t i = 0; i < COUNT(clips); i++) {
            Poses frames = {0};
            PUSH(&frames, (Place *)out.low.rest);
            PUSH(&out.low_clips, (WeaponClip){clips[i], frames, 15});
        }
    }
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

/* A pack that lists one weapon with the first of its cues. */
static Pack made_pack_of(const Source *source, const WeaponRow *row, size_t cues)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    LevelPictures pictures = {.pack = &pack};
    pack_add_from(&pack, "levels/demo/one/level.bin", bytes_text("level"), made_row());
    Arenas arenas = {0};
    PUSH(&arenas, (Arena){.id = "one", .title = "One", .level = "levels/demo/one/level.bin"});
    catalog_add(&pack, "rompack", "Demo", nullptr, 0, &arenas);
    Weapon weapon = made_weapon(row, &pictures);
    weapon.cues.count = cues;
    WeaponEntries entries = {0};
    PUSH(&entries, weapon_write(&pack, &pictures, &weapon, one_sound));
    catalog_add_weapons(&pack, &entries);
    return pack;
}

/* A pack that lists one launcher. */
static Pack made_pack(const Source *source) { return made_pack_of(source, &LAUNCHER, 3); }

static const Json *clip_named(const Json *weapon, const char *name)
{
    const Json *clips = json_get(json_get(json_get(weapon, "high"), "clips"), "clips");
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
    const Json *entry = json_get(json_get(pack_json(&pack, "data/demo/pack.json"), "content"), "weapons")->items[0];
    CHECK(entry->count == 4 && !strcmp(json_get_text(entry, "weapon"), "data/demo/launcher/weapon.json"));
    const Json *pools = json_get(json_get(pack_json(&pack, "data/demo/pack.json"), "content"), "ammo_pools");
    CHECK(pools->count == 1 && !strcmp(json_get_text(pools->items[0], "id"), "super") && json_get_int(pools->items[0], "max") == 3);
    const Json *weapon = pack_json(&pack, "data/demo/launcher/weapon.json"), *ammo = json_get(weapon, "ammo");
    CHECK(json_number(json_get(json_get(json_get(weapon, "high"), "rig"), "position")->items[1]) == -0.3);
    CHECK(ammo->count == 2 && json_get_int(ammo, "magazine") == 0);
    const Json *mode = json_get(weapon, "modes")->items[0], *second = json_get(weapon, "modes")->items[1];
    CHECK(json_get_number(mode, "damage") == 50 && json_get_number(mode, "interval") == 0.5 && json_get_int(mode, "cost") == 1);
    CHECK(json_get_number(json_get(mode, "projectile"), "speed") == 40);
    CHECK(json_get_number(second, "damage") == 7 && !json_find(second, "projectile") && json_get_int(second, "cost") == 2);
    CHECK(pack_find(&pack, "images/demo/launcher.png") && pack_find(&pack, "models/demo/launcher_high.glb"));
}

static void a_held_weapon_has_the_size_of_a_thing_in_a_hand(void)
{
    const AuditFigures none = {0};
    const AuditRules rules = {0};
    Source source = made_source();
    WeaponRow row = LAUNCHER;
    Pack fits = made_pack_of(&source, &row, 3);
    audit_check(&fits, &none, &rules);
    row.length = 8; /* the units of another game */
    Pack huge = made_pack_of(&source, &row, 3);
    REFUSED("the weapon launcher is 8.00 m long", audit_check(&huge, &none, &rules));
    row.length = 0.08;
    Pack tiny = made_pack_of(&source, &row, 3);
    REFUSED("the weapon launcher is 0.08 m long", audit_check(&tiny, &none, &rules));
}

/* A pack may bring a second view for a game that draws its weapons in low detail. It is whole in itself. */
static void a_view_in_low_detail_is_checked_as_the_high_one_is(void)
{
    static const char path[] = "data/demo/launcher/weapon.json";
    Source source = made_source();
    Pack pack = made_pack(&source);
    Json *weapon = json_copy(pack_json(&pack, path)), *low = json_copy(json_get(pack_json(&pack, path), "high"));
    json_set(weapon, "low", low);
    pack_find(&pack, path)->data = json_write(weapon, false);
    catalog_check(&pack);
    const Json *clips = json_get(json_get(low, "clips"), "clips");
    Json *last = clips->items[clips->count - 1];
    CHECK(!strcmp(json_get_text(last, "name"), "alt_fire"));
    json_set(last, "name", json_text("charge"));
    pack_find(&pack, path)->data = json_write(weapon, false);
    REFUSED("alt_fire is not in both high and low", catalog_check(&pack));
    json_set(low, "model", json_text("models/demo/absent.glb"));
    pack_find(&pack, path)->data = json_write(weapon, false);
    REFUSED("absent.glb, which the pack does not hold", catalog_check(&pack));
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
    CHECK(le32(keys, 12) == 7 && json_get(json_get(json_get(weapon, "high"), "clips"), "clips")->count == 7); /* two of them show the keys of idle */
    catalog_check(&pack);
    uint8_t *head = mem(keys.size, 1);
    memcpy(head, keys.data, keys.size);
    head[12] = 5; /* the clips that have keys of their own */
    pack_find(&pack, "data/demo/launcher/clips.bin")->data = (Bytes){head, keys.size};
    REFUSED("not those of its joints and clips", catalog_check(&pack));
}

/* The parts of the first mesh of a model of the pack. */
static const Json *parts_of(const Pack *pack, const char *path)
{
    Bytes model = pack_bytes(pack, path);
    const Json *document = json_read(cut(model, 20, 20 + le32(model, 12)), path);
    return json_get(json_get(document, "meshes")->items[0], "primitives");
}

/* The game refuses a skinned model with a part that names no joint, and a still one has none to name. */
static void each_part_of_the_view_names_its_joint(void)
{
    Source source = made_source();
    Pack pack = made_pack(&source);
    const Json *view = parts_of(&pack, "models/demo/launcher_high.glb"), *held = parts_of(&pack, "models/demo/launcher.glb");
    CHECK(view->count == 2 && held->count == 1 && !json_find(held->items[0], "extras"));
    for (size_t i = 0; i < view->count; i++) {
        CHECK(json_get_int(json_get(view->items[i], "extras"), "bone") == (int64_t)i);
    }
}

/* An arsenal with one effect, 7: a hurt of 50 with the stored burst radius of the grenade of the second game, and a sound. */
static LaterArsenal made_effect(int sound)
{
    uint8_t *pool = mem(128, 1), *numbers = mem(12, 1), *row = mem(8 + 60, 1);
    pool[34] = 50;         /* the hurt of flesh */
    pool[36] = 10240 >> 8; /* its burst radius */
    numbers[3] = 4;        /* a table: its stride, its count and its rows */
    numbers[7] = 1;
    numbers[11] = 7;
    row[3] = 60;
    row[7] = 1;
    row[8 + 0x0D] = (uint8_t)sound;
    row[8 + 0x2B] = row[8 + 0x33] = row[8 + 0x3B] = 64; /* direction, motion and parameters */
    Bytes *parts = mem(3, sizeof *parts);
    parts[0] = (Bytes){pool, 128};
    parts[1] = (Bytes){numbers, 12};
    parts[2] = (Bytes){row, 8 + 60};
    return (LaterArsenal){.effects = {parts, 3}};
}

static void a_burst_of_the_second_game_takes_its_whole_half_word(void)
{
    LaterArsenal arsenal = made_effect(77);
    CHECK(fabs(later_shot(&arsenal, 7).splash_radius / LATER_METRES - 40) < 1e-9); /* a scale that nobody read */
    arsenal.splash_scale = 0.04;
    CHECK(fabs(later_shot(&arsenal, 7).splash_radius / LATER_METRES - 409.6) < 1e-9);
    ((uint8_t *)arsenal.effects.items[0].data)[37] = 1; /* the grenade has no low byte, so set one: 10241 stored */
    CHECK(fabs(later_shot(&arsenal, 7).splash_radius / LATER_METRES - 409.64) < 1e-9);
}

static void a_click_before_the_shot_is_not_its_sound(void)
{
    LaterArsenal shot = made_effect(77), silent = made_effect(0);
    CHECK(later_fire_sound(&shot, 7, 5) == 77);
    CHECK(later_fire_sound(&silent, 7, 5) == 5);
}

static void a_shift_to_the_right_lands_on_the_right(void)
{
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    LevelPictures pictures = {.pack = &pack};
    Weapon weapon = made_weapon(&LAUNCHER, &pictures);
    double x = weapon.view.batches.items[1].corners[0].position.v[0];
    later_stand(&weapon, (const double[]){1, 2, 3});
    /* +x of a view is to the left. A unit of the shift is 102.4 units of the model, each 0.4 mm. */
    CHECK(vec_apart(weapon.eye, (Vec){{-0.04096, -0.08192, 0.12288}}) < 1e-9);
    CHECK(x != 0 && weapon.view.batches.items[1].corners[0].position.v[0] == x); /* the program does not mirror */
    CHECK(weapon.held.batches.items[0].corners[0].position.v[0] == x);
    WeaponRow two = LAUNCHER;
    two.view = 2;
    weapon = made_weapon(&two, &pictures);
    later_stand(&weapon, (const double[]){1, 2, 3});
    CHECK(weapon.low.batches.items[0].corners[0].position.v[0] < 0); /* nor the view in low detail */
}

static void a_second_model_is_the_view_in_low_detail(void)
{
    static const char path[] = "data/demo/launcher/weapon.json", low_model[] = "models/demo/launcher_low.glb";
    Source source = made_source();
    WeaponRow two = LAUNCHER;
    two.view = 2;
    Pack one = made_pack(&source), both = made_pack_of(&source, &two, 3);
    CHECK(!json_find(pack_json(&one, path), "low") && !pack_find(&one, low_model));
    catalog_check(&both);
    const Json *weapon = pack_json(&both, path), *low = json_get(weapon, "low");
    CHECK(!strcmp(json_get_text(low, "model"), low_model) && pack_find(&both, low_model));
    const Json *moves = json_get(low, "clips");
    CHECK(!strcmp(json_get_text(moves, "tracks"), "data/demo/launcher/clips_low.bin"));
    CHECK(json_get(json_get(low, "rig"), "joints")->count == 1 && json_get(json_get(json_get(weapon, "high"), "rig"), "joints")->count == 2);
    CHECK(pack_bytes(&both, "data/demo/launcher/clips_low.bin").size == 16 + 5 * 28);
    CHECK(later_low_model(1208, 6208) == 6208 && later_low_model(-1, 6223) == -1 && later_low_model(1208, -1) == -1);
}

static void a_cue_without_a_sound_is_missing(void)
{
    Source source = made_source();
    Pack pack = made_pack(&source);
    const Json *table = pack_json(&pack, "data/demo/cues.json"), *owner = json_get(table, "owners")->items[0];
    CHECK(!strcmp(json_get_text(json_get(owner, "owner"), "kind"), "weapon"));
    CHECK(json_get(table, "cues")->count == 2 && json_get(owner, "missing")->count == 10);
    LevelPictures pictures = {.pack = &pack};
    Weapon weapon = made_weapon(&LAUNCHER, &pictures);
    CueOwner other = {.owner = JSON_NEW({"kind", json_text("weapon")}, {"id", json_text("other")}), .sources = weapon.sources};
    PUSH(&other.wishes, (CueWish){.cue = "footstep", .number = 1});
    REFUSED("no weapon has", cues_add(&pack, &other, 1, one_sound));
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

/* An object of the cartridge with one node, which holds one plain face: the muzzle, the breech and the sight of a gun. It is y up and its
 * barrel points along -z. */
static Bytes made_gun(void)
{
    static const int corners[][3] = {{0, 0, -30}, {0, 0, 0}, {0, 8, 0}};
    enum { ROW = 16, POINTS = COUNT(corners) };
    static const uint8_t none[8] = {0}, words[] = {0, 0, 0, 2, 0, 0, 0, 1, 0, 1 << 5 | 2};
    static const uint8_t head[24] = {[0] = 0xFF, [1] = 0xFF, [2] = 0xFF, [3] = 0xFF, [8] = 9, [11] = 255};
    uint8_t *points = mem(8 + ROW * POINTS, 1); /* one plane for each byte of a row */
    points[3] = ROW;
    points[7] = POINTS;
    for (size_t i = 0; i < POINTS; i++) {
        for (size_t k = 0; k < 3; k++) {
            points[8 + 2 * k * POINTS + i] = (uint8_t)(corners[i][k] >> 8);
            points[8 + (2 * k + 1) * POINTS + i] = (uint8_t)corners[i][k];
        }
        points[8 + 12 * POINTS + i] = 127; /* the normal faces +x */
    }
    Bytes nothing = {none, sizeof none};
    Bytes batch = SET({head, sizeof head}, {words, sizeof words}, {points, 8 + ROW * POINTS});
    return SET(nothing, SET(nothing, SET(SET(nothing, nothing, SET(SET(batch))))), nothing);
}

/* The hand and the ground both show such an object, so it stands up as it is read. */
static void an_object_of_the_world_stands_up(void)
{
    static const uint8_t number[] = {409 >> 8, 409 & 255};
    Source source = made_source();
    source.data = SET(made_gun());
    Pack pack = pack_new("demo", &source, "demo", "1");
    Bytes numbers[] = {{number, sizeof number}};
    Turok1Arsenal arsenal = {.pack = &pack, .objects = spans(source.data, 0), .numbers = {numbers, 1}, .pictures = {.pack = &pack}};
    WeaponMesh gun = turok1_still(&arsenal, "gun", 409, 0.1, json_list());
    CHECK(gun.batches.count == 1 && gun.batches.items[0].corner_count == 3 && !gun.joint_count);
    WeaponTip muzzle = weapon_tip(&gun, nullptr);
    Vec low, high;
    weapon_box(&gun, &low, &high);
    CHECK(fabs(muzzle.at.v[2] - 3) < 1e-9 && fabs(muzzle.at.v[1]) < 1e-9);
    CHECK(fabs(low.v[2]) < 1e-9 && fabs(low.v[1]) < 1e-9 && fabs(high.v[1] - 0.8) < 1e-9);
    const Batch *face = &gun.batches.items[0];
    Vec around[3];
    for (int k = 0; k < 3; k++) {
        around[k] = face->corners[face->faces.items[0].corner[k]].position;
    }
    CHECK(vec_dot(triangle_normal(around), face->corners[0].normal) > 0);
}

/* Where the barrel of the pickup model of each weapon points before its turn. The turn lays it along +z with its top up. */
static void each_held_weapon_points_ahead(void)
{
    static const struct {
        const char *id;
        Vec barrel;
    } others[] = {{"pistol", {{-1, 0, 0}}}, {"pulse_rifle", {{0, 0, -1}}}};
    const WeaponRow *row;
    for (size_t i = 0; (row = turok1_weapon_at(i)); i++) {
        Vec barrel = {{0, 0, 1}};
        for (size_t k = 0; k < COUNT(others); k++) {
            barrel = strcmp(row->id, others[k].id) ? barrel : others[k].barrel;
        }
        bool bow = !strcmp(row->group, "arrows"); /* it lies before the eye, 20 degrees off level, and stands upright in a hand */
        Vec up = bow ? (Vec){{-cos(20 * M_PI / 180), sin(20 * M_PI / 180), 0}} : (Vec){{0, 1, 0}};
        Vec ahead = quat_rotate(row->turn, barrel), top = quat_rotate(row->turn, up);
        CHECK(fabs(ahead.v[2] - 1) < 1e-6 && fabs(top.v[1] - 1) < 1e-6);
    }
}

/* A black core in a clear shell of the same grey picture, as a pod of the second game has it. A level has no blending and
 * drops the shell. */
static void a_clear_shell_is_blended_over_its_core(void)
{
    static const uint8_t head[] = {3, 2, 1, 1}, picks[] = {0x01, 0x10}, greys[] = {0x00, 0x00, 0xFF, 0x80};
    Source source = made_source();
    source.data = SET(SET({head, sizeof head}, SET({picks, sizeof picks}), SET({greys, sizeof greys})));
    Pack pack = pack_new("demo", &source, "demo", "1");
    LevelPictures pictures = {.pack = &pack, .bank = spans(source.data, 0), .blends = true};
    Batches batches = {0};
    for (int i = 0; i < 3; i++) {
        Batch batch = made_quad(0, 0, 1, i);
        batch.skin = (Skin){.tinted = true, .tint = {0xFF8040FF, 0xFF804000}};
        batch.blend = i > 0;
        batch.double_sided = i > 1;
        PUSH(&batches, batch);
    }
    WeaponMesh pod = weapon_mesh("pod", &batches, nullptr, nullptr, 0, nullptr, 1, &pictures);
    CHECK(pod.batches.count == 3);
    LevelPictures level = {.pack = &pack, .bank = pictures.bank};
    CHECK(!level_picture_add(&level, &batches.items[1]));
    Bytes blob;
    const Json *materials = json_get(glb_parts(weapon_model(&pod, &pictures), &blob), "materials");
    static const char *const modes[] = {"MASK", "BLEND", "BLEND"};
    static const bool both[] = {true, false, true};
    CHECK(materials->count == COUNT(modes));
    for (size_t i = 0; i < materials->count; i++) {
        CHECK(!strcmp(json_get_text(materials->items[i], "alphaMode"), modes[i]));
        CHECK(json_get(materials->items[i], "doubleSided")->truth == both[i]);
    }
    const Json *shown = json_get(json_get(materials->items[1], "extras"), "variations");
    Picture shell = png_read(pack_bytes(&pack, shown->items[0]->text));
    CHECK(shown->count == 1 && shell.rgba[3] == 0 && shell.rgba[7] == 0x80 && shell.rgba[4] == 255 && shell.rgba[5] == 0x80);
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
        {"\"kind\": \"explosive\"", "\"kind\": \"homing\"", "only a homing shot and a boomerang turn"},
        {"\"ammo_pool\": \"super\"", "\"ammo_pool\": \"bullets\"", "its rounds do not fit"},
        {"\"ammo_pool\": \"super\"", "\"ammo_pool\": \"arrows\"", "no ammo pool arrows"},
        {"\"slot_group\": \"super\"", "\"slot_group\": \"arrows\"", "no group arrows"},
        {"\"slot_group\": \"super\"", "\"slot_group\": \"melee\"", "group melee does not fit"},
        {"\"slot_group\": \"super\"", "\"slot_group\": \"energy\"", "puts a power weapon into a loadout"},
        {"\"cost\": 2", "\"cost\": 4", "costs more than super holds"},
        {"\"high\"", "\"model_1p\"", "is missing"},
        {"\"high\": {", "\"low\": {}, \"high\": {", "is missing"},
        {"\"turn_rate\": 0", "\"turn_rate\": 90", "only a homing shot and a boomerang turn"},
        {"models/demo/launcher_high.glb", "models/demo/gone.glb", "does not hold"},
        {"\"suppressed\": false", "\"suppressed\": true", "only a hitscan weapon is suppressed"},
        {"\"id\": \"launcher\"", "\"id\": \"other\"", "holds the weapon other"},
        {"models/demo/launcher.glb", "models/demo/absent.glb", "does not hold"},
        {"\"name\": \"reload\"", "\"name\": \"charge\"", "0 clips reload"},
        {"\"second_button\": \"mode_swap\"", "\"menu_model\": \"models/demo/launcher.glb\"", "second_button stands with two modes"},
        {"\"mode_swap\"", "\"ammo_swap\"", "alt_ammo_icon stands with ammo_swap"},
        {"\"trigger\": \"auto\"", "\"ammo_pool\": \"super\", \"trigger\": \"auto\"", "in the second mode of an ammo_swap"},
        {"\"trigger\": \"auto\"", "\"trigger\": \"draw\"", "windup does not fit"},
    };
    Source source = made_source();
    for (size_t i = 0; i < COUNT(breaks); i++) {
        Pack pack = made_pack(&source);
        replace(&pack, path, breaks[i].old, breaks[i].new);
        REFUSED(breaks[i].why, catalog_check(&pack));
    }
}

/* A mode of every kind takes every move. A melee mode and a boomerang have to name one, and every other mode may name none. */
static void a_mode_of_any_kind_takes_any_attack(void)
{
    static const struct {
        const char *pool, *group;
        ModeRow mode;
        bool owed;
    } kinds[] = {
        {"super", "super", {.kind = "hitscan", .trigger = "auto", .damage = 7, .interval = 0.1, .range = 90}, false},
        {"super", "super", {.kind = "beam", .trigger = "auto", .damage = 7, .interval = 0.1, .range = 90}, false},
        {"super", "super", {.kind = "projectile", .trigger = "single", .range = 90, .flight_size = 0.5}, false},
        {"super", "super", {.kind = "homing", .trigger = "single", .range = 90, .flight_size = 0.5, .turn_rate = 90}, false},
        {"super", "super", {.kind = "explosive", .trigger = "single", .splash = 40, .splash_radius = 5, .range = 90}, false},
        {"none", "melee", {.kind = "melee", .trigger = "auto", .damage = 30, .range = 4}, true},
        {"none", "thrown", {.kind = "projectile", .trigger = "single", .range = 70, .turn_rate = 720}, true}, /* a boomerang */
    };
    static const char *const moves[] = {"shot", "swing", "stab", "throw", nullptr};
    Source source = made_source();
    for (size_t k = 0; k < COUNT(kinds); k++) {
        for (size_t m = 0; m < COUNT(moves); m++) {
            WeaponRow row = LAUNCHER;
            row.pool = kinds[k].pool;
            row.group = kinds[k].group;
            row.modes[0] = kinds[k].mode;
            row.modes[0].attack = moves[m];
            row.modes[1] = (ModeRow){0};
            row.second_button = nullptr;
            Pack pack = made_pack_of(&source, &row, 1);
            if (kinds[k].owed && !moves[m]) {
                REFUSED("names no attack", catalog_check(&pack));
            } else {
                catalog_check(&pack);
            }
        }
    }
}

/* A weapon in the form before this one is refused by its schema: the fields it had, the kind it said twice and any other version. */
static void a_weapon_of_another_form_is_refused(void)
{
    static const char path[] = "data/demo/launcher/weapon.json";
    static const struct {
        const char *old, *new, *why;
    } breaks[] = {
        {"\"schema\"", "\"archetype\": \"projectile\", \"schema\"", "archetype is not a known field"},
        {"\"schema\"", "\"rig_1p\": {}, \"schema\"", "rig_1p is not a known field"},
        {"\"model_world\"", "\"model_3p\"", "model_world is missing"},
        {"\"muzzle_world\"", "\"muzzle_3p\"", "muzzle_world is missing"},
        {"monkeywars.weapon/1", "monkeywars.weapon/2", "not allowed"},
        {"monkeywars.weapon/1", "motech.weapon/1", "not allowed"},
        {"\"trigger\": \"single\"", "\"attack\": \"kick\", \"trigger\": \"single\"", "not allowed"},
    };
    Source source = made_source();
    for (size_t i = 0; i < COUNT(breaks); i++) {
        Pack pack = made_pack(&source);
        schema_check_file(path, pack_bytes(&pack, path));
        replace(&pack, path, breaks[i].old, breaks[i].new);
        REFUSED(breaks[i].why, schema_check_file(path, pack_bytes(&pack, path)));
    }
}

/* One listing row of a made pool. */
static Json *made_pool(const char *id, const char *kind, const char *fallback)
{
    Json *out = JSON_NEW({"id", json_text(id)}, {"title", json_text("Made")}, {"max", json_int(9)}, {"start", json_int(1)},
                         {"pickup_amount", json_int(1)}, {"kind", json_text(kind)});
    if (fallback) {
        json_set(out, "fallback_pool", json_text(fallback));
    }
    return out;
}

static void check_one_pool(Json *pool, const char *const *used, size_t count)
{
    Json *pools = json_list();
    json_push(pools, pool);
    ammo_pools_check(pools, used, count);
}

static void a_shared_pool_needs_two_weapons(void)
{
    static const char *const used[] = {"cells", "none", "cells"};
    check_one_pool(made_pool("cells", "shared", "energy"), used, 3);
    check_one_pool(made_pool("cells", "power_pickup", nullptr), used, 1);
    REFUSED("too few", check_one_pool(made_pool("cells", "shared", "energy"), used, 2));
    REFUSED("too few", check_one_pool(made_pool("cells", "power_pickup", nullptr), used + 1, 1));
    REFUSED("does not fit its kind", check_one_pool(made_pool("cells", "shared", nullptr), used, 3));
    REFUSED("does not fit its kind", check_one_pool(made_pool("cells", "power_pickup", "energy"), used, 3));
    REFUSED("keeps the word", check_one_pool(made_pool("melee", "shared", "energy"), used, 3));
    REFUSED("keeps the word", check_one_pool(made_pool("bullets", "shared", "energy"), used, 3));
}

typedef const WeaponRow *(*WeaponAt)(size_t index);
static const WeaponAt GAMES[] = {turok1_weapon_at, turok2_weapon_at, turok3_weapon_at};

/* Every weapon that a player of the three games carries is there, on a known pool, and each pool of a pack has enough weapons. */
static void the_weapons_of_the_three_games_share_their_pools(void)
{
    static const size_t counts[] = {15, 26, 25};
    static const char *const moves[] = {"swing", "stab", "throw"};
    for (size_t g = 0; g < COUNT(GAMES); g++) {
        const char *used[64];
        size_t count = 0;
        for (const WeaponRow *row; 2 * count < COUNT(used) && (row = GAMES[g](count)); count++) {
            used[2 * count] = row->pool;
            used[2 * count + 1] = row->modes[1].pool ? row->modes[1].pool : "none";
            CHECK(ammo_store(row->pool) || !strcmp(row->pool, "none") || ammo_pool(row->pool));
            CHECK((!strcmp(row->group, "melee")) == !strcmp(row->modes[0].kind, "melee"));
            for (size_t m = 0; m < COUNT(row->modes) && row->modes[m].kind; m++) {
                const int move = row->modes[m].attack ? text_index(moves, COUNT(moves), row->modes[m].attack) : -1;
                CHECK((move >= 0) == (row->modes[m].attack != nullptr));
                CHECK((move == 0 || move == 1) == !strcmp(row->modes[m].kind, "melee"));
            }
        }
        CHECK(count == counts[g]);
        ammo_pools_check(ammo_pool_rows(used, 2 * count), used, 2 * count);
    }
}

static const WeaponRow *row_named(WeaponAt at, const char *id)
{
    const WeaponRow *row = nullptr;
    for (size_t i = 0; (row = at(i)) && strcmp(row->id, id); i++) {
    }
    NEED(row, "no weapon %s", id);
    return row;
}

/* How a body uses each weapon that is no gun and no bow, and no other one names a move. */
static void each_weapon_of_the_hand_says_how_it_is_used(void)
{
    static const struct {
        WeaponAt at;
        const char *id, *attack;
    } want[] = {
        {turok1_weapon_at, "knife", "swing"},       {turok2_weapon_at, "talon", "swing"},       {turok2_weapon_at, "war_blade", "swing"},
        {turok2_weapon_at, "sunfire_pod", "throw"}, {turok2_weapon_at, "razor_wind", "throw"},  {turok2_weapon_at, "raptor_claw", "swing"},
        {turok3_weapon_at, "tomahawk", "swing"},    {turok3_weapon_at, "razor_wind", "throw"},  {turok3_weapon_at, "blade", "swing"},
        {turok3_weapon_at, "spear", "stab"},        {turok3_weapon_at, "claw", "swing"},
    };
    size_t named = 0;
    for (size_t i = 0; i < COUNT(want); i++) {
        const char *attack = row_named(want[i].at, want[i].id)->modes[0].attack;
        CHECK(attack && !strcmp(attack, want[i].attack));
    }
    for (size_t g = 0; g < COUNT(GAMES); g++) {
        for (size_t i = 0; GAMES[g](i); i++) {
            named += GAMES[g](i)->modes[0].attack != nullptr;
        }
    }
    CHECK(named == COUNT(want));
}

static void each_named_weapon_stands_where_it_belongs(void)
{
    static const struct {
        WeaponAt at;
        const char *id, *pool, *group, *kind;
        bool comes_back;
    } want[] = {
        {turok1_weapon_at, "knife", "none", "melee", "melee", false},
        {turok1_weapon_at, "bow", "arrows", "arrows", "projectile", false},
        {turok1_weapon_at, "chronoscepter", "super", "super", "explosive", false},
        {turok1_weapon_at, "fusion_cannon", "super", "super", "explosive", false},
        {turok2_weapon_at, "talon", "none", "melee", "melee", false},
        {turok2_weapon_at, "war_blade", "none", "melee", "melee", false},
        {turok2_weapon_at, "razor_wind", "none", "thrown", "projectile", true},
        {turok2_weapon_at, "nuke", "super", "super", "explosive", false},
        {turok3_weapon_at, "blade", "none", "melee", "melee", false},
        {turok3_weapon_at, "tomahawk", "none", "melee", "melee", false},
        {turok3_weapon_at, "razor_wind", "none", "thrown", "projectile", true},
        {turok3_weapon_at, "silenced_pistol", "bullets", "bullets", "hitscan", false},
        {turok3_weapon_at, "vampire_gun", "bio", "bio", "beam", false},
        {turok3_weapon_at, "cerebral_burst", "bio", "power", "homing", false},
    };
    for (size_t i = 0; i < COUNT(want); i++) {
        const WeaponRow *row = row_named(want[i].at, want[i].id);
        CHECK(!strcmp(row->pool, want[i].pool) && !strcmp(row->group, want[i].group) && !strcmp(row->modes[0].kind, want[i].kind));
        CHECK((!strcmp(want[i].kind, "projectile") && row->modes[0].turn_rate > 0) == want[i].comes_back);
        CHECK(row->suppressed == !strcmp(row->id, "silenced_pistol"));
    }
}

/* The bows are drawn, and the second button of each two-mode Turok weapon turns to its other ammunition. */
static void each_two_mode_weapon_says_its_second_button(void)
{
    static const struct {
        WeaponAt at;
        const char *id, *pool;
    } swaps[] = {
        {turok1_weapon_at, "tek_bow", "tek_arrows"},            {turok1_weapon_at, "shotgun", "explosive_shells"},
        {turok1_weapon_at, "auto_shotgun", "explosive_shells"}, {turok2_weapon_at, "tek_bow", "tek_arrows"},
        {turok2_weapon_at, "shotgun", "explosive_shells"},      {turok2_weapon_at, "shredder", "explosive_shells"},
    };
    for (size_t i = 0; i < COUNT(swaps); i++) {
        const WeaponRow *row = row_named(swaps[i].at, swaps[i].id);
        CHECK(row->second_button && !strcmp(row->second_button, "ammo_swap"));
        CHECK(row->modes[1].pool && !strcmp(row->modes[1].pool, swaps[i].pool) && !row->modes[0].pool);
    }
    static const char *const bows[] = {"bow", "tek_bow"};
    for (size_t g = 0; g < COUNT(GAMES); g++) {
        for (size_t i = 0; i < COUNT(bows); i++) {
            const WeaponRow *row = row_named(GAMES[g], bows[i]);
            for (size_t m = 0; m < COUNT(row->modes) && row->modes[m].kind; m++) {
                CHECK(!strcmp(row->modes[m].trigger, "draw"));
            }
        }
    }
    size_t two = 0;
    for (size_t g = 0; g < COUNT(GAMES); g++) {
        for (size_t i = 0; GAMES[g](i); i++) {
            const WeaponRow *row = GAMES[g](i);
            CHECK((row->second_button != nullptr) == (row->modes[1].kind != nullptr));
            two += row->second_button != nullptr;
        }
    }
    CHECK(two == COUNT(swaps));
}

/* A written ammo swap names its second button, its second pool and the picture of that ammunition, and a drawn mode passes. */
static void an_ammo_swap_is_written_with_its_second_pool(void)
{
    static const char path[] = "data/demo/launcher/weapon.json";
    WeaponRow bow = LAUNCHER;
    bow.second_button = "ammo_swap";
    bow.modes[0].trigger = "draw";
    bow.modes[0].windup = 0.6;
    bow.modes[1].pool = "tek_arrows";
    Source source = made_source();
    Pack pack = made_pack_of(&source, &bow, 3);
    catalog_check(&pack);
    schema_check_file(path, pack_bytes(&pack, path));
    const Json *written = pack_json(&pack, path), *modes = json_get(written, "modes");
    CHECK(!strcmp(json_get_text(written, "second_button"), "ammo_swap"));
    CHECK(!strcmp(json_get_text(modes->items[0], "trigger"), "draw") && !json_find(modes->items[0], "ammo_pool"));
    CHECK(!strcmp(json_get_text(modes->items[1], "ammo_pool"), "tek_arrows"));
    CHECK(pack_find(&pack, json_get_text(written, "alt_ammo_icon")));
    CHECK(json_get(json_get(pack_json(&pack, "data/demo/pack.json"), "content"), "ammo_pools")->count == 2);
}

/* A suppressed shot has no light and no tracer, and its sound fades fast. */
static void a_suppressed_shot_gives_nothing_away(void)
{
    WeaponRow quiet = LAUNCHER;
    quiet.pool = quiet.group = "bullets";
    quiet.suppressed = true;
    quiet.start = quiet.pickup = 50;
    quiet.modes[0] = LAUNCHER.modes[1];
    quiet.modes[1] = (ModeRow){0};
    quiet.second_button = nullptr;
    Source source = made_source();
    Pack pack = made_pack_of(&source, &quiet, 1); /* with the cue of the shot alone */
    catalog_check(&pack);
    const Json *written = pack_json(&pack, "data/demo/launcher/weapon.json"), *mode = json_get(written, "modes")->items[0];
    CHECK(json_get(written, "suppressed")->truth && !json_find(mode, "muzzle_light") && !json_find(mode, "beam"));
    CHECK(json_get_int(json_get(written, "ammo"), "start") == 50 && json_find(mode, "impact_light"));
    CHECK(json_get_int(json_get(pack_json(&pack, "data/demo/cues.json"), "cues")->items[0], "falloff") == 0);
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
        {"a_held_weapon_has_the_size_of_a_thing_in_a_hand", a_held_weapon_has_the_size_of_a_thing_in_a_hand},
        {"a_view_in_low_detail_is_checked_as_the_high_one_is", a_view_in_low_detail_is_checked_as_the_high_one_is},
        {"a_missing_reload_shows_the_keys_of_idle", a_missing_reload_shows_the_keys_of_idle},
        {"each_part_of_the_view_names_its_joint", each_part_of_the_view_names_its_joint},
        {"a_cue_without_a_sound_is_missing", a_cue_without_a_sound_is_missing},
        {"a_second_model_is_the_view_in_low_detail", a_second_model_is_the_view_in_low_detail},
        {"a_burst_of_the_second_game_takes_its_whole_half_word", a_burst_of_the_second_game_takes_its_whole_half_word},
        {"a_click_before_the_shot_is_not_its_sound", a_click_before_the_shot_is_not_its_sound},
        {"a_shift_to_the_right_lands_on_the_right", a_shift_to_the_right_lands_on_the_right},
        {"the_barrel_and_the_grip_stand_where_the_contract_wants_them", the_barrel_and_the_grip_stand_where_the_contract_wants_them},
        {"an_object_of_the_world_stands_up", an_object_of_the_world_stands_up},
        {"each_held_weapon_points_ahead", each_held_weapon_points_ahead},
        {"a_clear_shell_is_blended_over_its_core", a_clear_shell_is_blended_over_its_core},
        {"a_broken_weapon_is_refused", a_broken_weapon_is_refused},
        {"a_mode_of_any_kind_takes_any_attack", a_mode_of_any_kind_takes_any_attack},
        {"a_weapon_of_another_form_is_refused", a_weapon_of_another_form_is_refused},
        {"a_shared_pool_needs_two_weapons", a_shared_pool_needs_two_weapons},
        {"the_weapons_of_the_three_games_share_their_pools", the_weapons_of_the_three_games_share_their_pools},
        {"each_weapon_of_the_hand_says_how_it_is_used", each_weapon_of_the_hand_says_how_it_is_used},
        {"each_named_weapon_stands_where_it_belongs", each_named_weapon_stands_where_it_belongs},
        {"each_two_mode_weapon_says_its_second_button", each_two_mode_weapon_says_its_second_button},
        {"an_ammo_swap_is_written_with_its_second_pool", an_ammo_swap_is_written_with_its_second_pool},
        {"a_suppressed_shot_gives_nothing_away", a_suppressed_shot_gives_nothing_away},
        {"a_hud_picture_keeps_its_colours_and_its_light", a_hud_picture_keeps_its_colours_and_its_light},
    };
    return (TestList){tests, COUNT(tests)};
}
