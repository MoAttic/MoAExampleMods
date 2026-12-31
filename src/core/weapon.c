#include "core/weapon.h"

#include <math.h>

#include "core/ammo_pool.h"
#include "core/files.h"
#include "core/number.h"

enum { ICON = 128 };

static const char *const CLIPS[] = {"idle", "raise", "lower", "fire", "reload", "empty", "alt_fire", "spin_up", "charge"};
enum { NEEDED_CLIPS = 6 };

const WeaponClip *weapon_clip(const WeaponClips *clips, const char *name)
{
    for (size_t i = 0; i < clips->count; i++) {
        if (!strcmp(clips->items[i].name, name)) {
            return &clips->items[i];
        }
    }
    return nullptr;
}

double weapon_flight_length(const ModeRow *mode)
{
    static const double LEVEL = 2; /* metres of a level for one of a figure */
    return LEVEL * (mode->flight_size > 0 ? mode->flight_size : 0.4);
}

static double cut4(double value) { return rounded(value, 4) + 0.0; }

static Json *vec_json(Vec v) { return json_floats((double[]){cut4(v.v[0]), cut4(v.v[1]), cut4(v.v[2])}, 3); }

static Json *quat_json(Quat q)
{
    double out[4];
    for (int k = 0; k < 4; k++) {
        out[k] = fmax(-1, fmin(1, rounded(q.v[k], 7) + 0.0));
    }
    return json_floats(out, 4);
}

static Json *light_json(const uint8_t colour[static 3], double intensity, double radius)
{
    double rgb[3];
    for (int k = 0; k < 3; k++) {
        rgb[k] = cut4(colour[k] / 255.0);
    }
    return JSON_NEW({"color", json_floats(rgb, 3)}, {"intensity", json_tidy(intensity)}, {"radius", json_tidy(radius)});
}

static Json *trail_json(const uint8_t colour[static 3], double width, double seconds)
{
    double rgba[4] = {0, 0, 0, 0.8};
    for (int k = 0; k < 3; k++) {
        rgba[k] = cut4(colour[k] / 255.0);
    }
    return JSON_NEW({"color", json_floats(rgba, 4)}, {"width", json_tidy(width)}, {"seconds", json_tidy(seconds)});
}

/* A clip that every weapon names, although no weapon of these cartridges reloads. One without it shows the keys of idle. */
static bool stands_in(const char *clip) { return !strcmp(clip, "reload") || !strcmp(clip, "empty"); }

/* The clips that a weapon names. Two of them may show the same keys, and the head of the file counts both. */
static size_t named_clips(const WeaponClips *held)
{
    size_t out = 0;
    for (size_t n = 0; n < COUNT(CLIPS); n++) {
        out += stands_in(CLIPS[n]) || weapon_clip(held, CLIPS[n]);
    }
    return out;
}

/* The clips as one MTCL file. A clip that is missing here shows the keys of idle, and no key is written twice. */
static Json *clips_json(const char *id, const WeaponClips *held_clips, size_t joints, const char *tracks, Buffer *out)
{
    size_t offsets[COUNT(CLIPS)] = {0};
    Json *rows = json_list();
    put_text(out, "MTCL");
    put_le32(out, 1);
    put_le32(out, (uint32_t)joints);
    put_le32(out, (uint32_t)named_clips(held_clips));
    for (size_t n = 0; n < COUNT(CLIPS); n++) {
        const WeaponClip *clip = weapon_clip(held_clips, CLIPS[n]);
        size_t held = n;
        if (!clip) {
            NEED(n >= NEEDED_CLIPS || stands_in(CLIPS[n]), "%s has no clip %s", id, CLIPS[n]);
            if (!stands_in(CLIPS[n])) {
                continue;
            }
            held = 0;
            clip = weapon_clip(held_clips, CLIPS[0]);
        } else {
            offsets[n] = out->size;
            for (size_t i = 0; i < clip->frames.count * joints; i++) {
                Place place = clip->frames.items[i / joints][i % joints];
                for (int k = 0; k < 7; k++) {
                    put_f32(out, k < 3 ? place.at.v[k] : place.turn.v[k - 3]);
                }
            }
        }
        NEED(clip->frames.count, "%s has the empty clip %s", id, CLIPS[n]);
        json_push(rows, JSON_NEW({"name", json_text(CLIPS[n])}, {"frames", json_int((int64_t)clip->frames.count)},
                                 {"rate", json_tidy(clip->rate)}, {"loop", json_bool(!n)},
                                 {"offset", json_int((int64_t)offsets[held])}));
    }
    return JSON_NEW({"tracks", json_text(tracks)}, {"clips", rows});
}

/* The tags stand on the joint that carries the muzzle, with the axes of the model: +z is forward and +x of the eject tag is the right side
 * of the weapon, where a case leaves. */
static Json *rig_json(const Weapon *weapon, const WeaponMesh *view)
{
    WeaponArms arms = weapon->arms;
    arms.joints = view == &weapon->view ? arms.joints : 0; /* they are numbers of joints of view. A low one has its own */
    static const Quat to_the_right = {{0, 1, 0, 0}};
    const Place *bind = world_of(view->parents, view->rest, view->joint_count);
    WeaponTip tip = weapon_tip(view, &arms);
    Vec low, high;
    WeaponMesh bare = weapon_still(view, &arms);
    weapon_box(&bare, &low, &high);
    Vec breech = {{tip.at.v[0], tip.at.v[1], (low.v[2] + high.v[2]) / 2}};
    Quat back = quat_inverse(bind[tip.joint].turn);
    const struct {
        const char *tag;
        Vec at;
        Quat turn;
    } tags[] = {{"tag_muzzle", tip.at, back}, {"tag_eject", breech, quat_multiply(back, to_the_right)}};
    Json *joints = json_list(), *mounts = json_list();
    for (size_t i = 0; i < view->joint_count; i++) {
        json_push(joints, JSON_NEW({"name", json_text(view->joints[i])}, {"parent", json_int(view->parents[i])}));
    }
    for (size_t i = 0; i < COUNT(tags); i++) {
        Vec at = quat_rotate(back, vec_minus(tags[i].at, bind[tip.joint].at));
        json_push(mounts, JSON_NEW({"tag", json_text(tags[i].tag)}, {"joint", json_text(view->joints[tip.joint])},
                                   {"position", vec_json(at)}, {"rotation", quat_json(tags[i].turn)}));
    }
    return JSON_NEW({"joints", joints}, {"tags", mounts}, {"position", vec_json(weapon->eye)}, {"rotation", quat_json(NO_TURN)},
                    {"scale", json_int(1)});
}

/* The number a person wrote, else the one of the cartridge. */
static double chosen(double written, double read) { return written > 0 ? written : read; }

static bool flies(const char *kind)
{
    return !strcmp(kind, "projectile") || !strcmp(kind, "homing") || !strcmp(kind, "explosive");
}

/* The model of a projectile, once in the pack for each weapon and mode. */
static Json *flight_json(Pack *pack, LevelPictures *pictures, const Weapon *weapon, size_t number)
{
    const WeaponRow *row = weapon->row;
    const ModeRow *mode = &row->modes[number];
    const Shot *shot = &weapon->shots[number];
    const char *name = text("%s_shot%zu", row->id, number + 1), *path = text("models/%s/%s.glb", pack->id, name);
    uint8_t colour[4] = {row->colour[0], row->colour[1], row->colour[2], 255};
    static const Vec middle = {{0.5, 0.5, 0.5}};
    double size = weapon_flight_length(mode);
    WeaponMesh bolt = weapon_bolt(name, colour);
    weapon_settle(&bolt, NO_TURN, size, middle);
    const WeaponMesh *mesh = weapon->flights[number] ? weapon->flights[number] : &bolt;
    pack_add(pack, path, weapon_model(mesh, pictures), json_copy(weapon->sources));
    double speed = chosen(mode->speed, shot->speed), life = chosen(mode->life, shot->life);
    NEED(speed > 0 && life > 0, "%s: a projectile without a speed or a life", row->id);
    Json *out = JSON_NEW({"model", json_text(path)}, {"scale", json_tidy(1)}, {"speed", json_float(cut4(speed))},
                         {"gravity", json_float(cut4(chosen(mode->gravity, shot->gravity)))}, {"life", json_float(cut4(life))},
                         {"radius", json_float(cut4(fmin(size / 6, 0.2)))}, {"bounces", json_int(mode->bounces)},
                         {"turn_rate", json_tidy(mode->turn_rate)}, {"trail", trail_json(row->colour, 0.04, 0.25)},
                         {"light", light_json(row->colour, 1.5, 3)});
    return out;
}

static Json *mode_json(Pack *pack, LevelPictures *pictures, const Weapon *weapon, size_t number)
{
    const WeaponRow *row = weapon->row;
    const ModeRow *mode = &row->modes[number];
    const Shot *shot = &weapon->shots[number];
    double damage = mode->damage > 0 ? mode->damage : shot->damage * chosen(mode->factor, 1);
    double interval = chosen(mode->interval, shot->interval), splash = chosen(mode->splash, shot->splash);
    int pellets = mode->pellets ? mode->pellets : shot->pellets ? shot->pellets : 1;
    int cost = !strcmp(row->pool, "none") ? 0 : mode->cost ? mode->cost : shot->cost > 0 ? shot->cost : 1;
    bool melee = !strcmp(mode->kind, "melee");
    NEED(interval > 0, "%s: a shot without an interval", row->id);
    Json *recoil = JSON_NEW({"pitch", json_tidy(mode->pitch)}, {"yaw", json_tidy(rounded(mode->pitch / 3, 2))},
                            {"kick", json_tidy(mode->kick)});
    Json *out = JSON_NEW({"kind", json_text(mode->kind)}, {"trigger", json_text(mode->trigger)}, {"damage", json_float(cut4(damage))},
                         {"head_multiplier", json_tidy(chosen(mode->head, 2))}, {"limb_multiplier", json_tidy(chosen(mode->limb, 1))},
                         {"interval", json_float(cut4(interval))}, {"windup", json_tidy(mode->windup)}, {"pellets", json_int(pellets)},
                         {"spread", json_float(cut4(chosen(mode->spread, shot->spread)))}, {"range", json_tidy(mode->range)},
                         {"cost", json_int(cost)}, {"recoil", recoil});
    if (mode->pool) {
        json_set(out, "ammo_pool", json_text(mode->pool));
    }
    if (mode->attack) {
        json_set(out, "attack", json_text(mode->attack));
    }
    if (splash > 0) {
        double radius = chosen(mode->splash_radius, shot->splash_radius);
        json_set(out, "splash", JSON_NEW({"damage", json_float(cut4(splash))}, {"radius", json_float(cut4(radius))}));
    }
    if (flies(mode->kind)) {
        json_set(out, "projectile", flight_json(pack, pictures, weapon, number));
    } else if (!strcmp(mode->kind, "beam")) {
        json_set(out, "beam", trail_json(row->colour, 0.06, fmin(interval, 0.2)));
    } else if (!melee && !row->suppressed) {
        json_set(out, "beam", trail_json(row->colour, 0.015, 0.05));
    }
    if (!melee) {
        Json *muzzle = light_json(row->colour, 2, 4), *impact = light_json(row->colour, splash > 0 ? 4 : 1, splash > 0 ? 8 : 2);
        json_set(muzzle, "seconds", json_tidy(0.08));
        json_set(impact, "seconds", json_tidy(splash > 0 ? 0.4 : 0.1));
        if (!row->suppressed) {
            json_set(out, "muzzle_light", muzzle);
        }
        json_set(out, "impact_light", impact);
    }
    return out;
}

/* No weapon of these cartridges reloads. A pool brings its own rounds, so only a weapon on a store of the game counts here. */
static Json *ammo_json(const WeaponRow *row)
{
    bool counts = ammo_store(row->pool);
    NEED(counts || !strcmp(row->pool, "none") || ammo_pool(row->pool), "%s: the pool %s is not known", row->id, row->pool);
    NEED(counts == (row->start > 0) && counts == (row->pickup > 0), "%s: its rounds do not fit the pool %s", row->id, row->pool);
    Json *out = JSON_NEW({"magazine", json_int(0)}, {"reload_seconds", json_int(0)});
    if (counts) {
        json_set(out, "start", json_int(row->start));
        json_set(out, "pickup", json_int(row->pickup));
    }
    return out;
}

/* What the second button does. An ammo_swap also has a picture of its second ammunition: a red bolt, since no cartridge holds one. */
static void add_second_button(Pack *pack, const LevelPictures *pictures, const Weapon *weapon, Json *document)
{
    static const uint8_t red[4] = {255, 80, 40, 255};
    static const Vec middle = {{0.5, 0.5, 0.5}};
    const WeaponRow *row = weapon->row;
    NEED((row->second_button != nullptr) == (row->modes[1].kind != nullptr), "%s: second_button stands with two modes", row->id);
    if (!row->second_button) {
        return;
    }
    json_set(document, "second_button", json_text(row->second_button));
    if (strcmp(row->second_button, "ammo_swap")) {
        return;
    }
    const char *path = text("images/%s/%s_alt_ammo.png", pack->id, row->id);
    WeaponMesh bolt = weapon_bolt(row->id, red);
    weapon_settle(&bolt, NO_TURN, 1, middle);
    pack_add(pack, path, weapon_picture(&bolt, pictures, ICON), json_copy(weapon->sources));
    json_set(document, "alt_ammo_icon", json_text(path));
}

WeaponEntry weapon_write(Pack *pack, LevelPictures *pictures, const Weapon *weapon, CueFinder find)
{
    const WeaponRow *row = weapon->row;
    const char *base = text("data/%s/%s", pack->id, row->id), *view = text("models/%s/%s_high.glb", pack->id, row->id);
    const char *held_path = text("models/%s/%s.glb", pack->id, row->id), *tracks = text("%s/clips.bin", base);
    WeaponMesh held = weapon->held.batches.count ? weapon->held : weapon_still(&weapon->view, &weapon->arms);
    held.name = row->id;
    weapon_settle(&held, row->turn, row->length, row->grip);
    WeaponTip muzzle = weapon_tip(&held, nullptr);
    Vec low, high;
    weapon_box(&held, &low, &high);
    Buffer keys = {0};
    Json *clips = clips_json(row->id, &weapon->clips, weapon->view.joint_count, tracks, &keys), *modes = json_list();
    pack_add(pack, view, weapon_model(&weapon->view, pictures), json_copy(weapon->sources));
    pack_add(pack, held_path, weapon_model(&held, pictures), json_copy(weapon->sources));
    pack_add(pack, tracks, bytes_of(&keys), json_copy(weapon->sources));
    const char *icon = weapon->icon;
    if (!icon) {
        icon = text("images/%s/%s.png", pack->id, row->id);
        pack_add(pack, icon, weapon_picture(&held, pictures, ICON), json_copy(weapon->sources));
    }
    for (size_t i = 0; i < COUNT(row->modes) && row->modes[i].kind; i++) {
        json_push(modes, mode_json(pack, pictures, weapon, i));
    }
    /* At a pickup place the weapon lies level with its lowest point on the ground. */
    Json *pose = JSON_NEW({"position", vec_json((Vec){{0, -low.v[1], -(low.v[2] + high.v[2]) / 2}})}, {"rotation", quat_json(NO_TURN)},
                          {"scale", json_int(1)});
    Json *preview = JSON_NEW({"scale", json_int(1)}, {"yaw", json_int(-90)}, {"pitch", json_int(10)}, {"y_offset", json_int(0)},
                             {"spin_speed", json_int(60)});
    Json *bot = JSON_NEW({"range_min", json_tidy(row->bot.range_min)}, {"range_max", json_tidy(row->bot.range_max)},
                         {"weight", json_tidy(row->bot.weight)}, {"lead", json_tidy(row->bot.lead)});
    Json *shown = JSON_NEW({"model", json_text(view)}, {"rig", rig_json(weapon, &weapon->view)}, {"clips", clips});
    Json *document = JSON_NEW({"schema", json_text("monkeywars.weapon/1")}, {"id", json_text(row->id)},
                              {"ammo_pool", json_text(row->pool)}, {"slot_group", json_text(row->group)},
                              {"suppressed", json_bool(row->suppressed)}, {"high", shown},
                              {"model_world", json_text(held_path)}, {"muzzle_world", vec_json(muzzle.at)}, {"pickup_pose", pose},
                              {"menu_preview", preview}, {"icon", json_text(icon)}, {"ammo", ammo_json(row)}, {"modes", modes},
                              {"bot", bot});
    if (weapon->crosshair) {
        json_set(document, "crosshair", json_text(weapon->crosshair));
    }
    add_second_button(pack, pictures, weapon, document);
    if (weapon->low.batches.count) {
        const char *low_path = text("models/%s/%s_low.glb", pack->id, row->id);
        pack_add(pack, low_path, weapon_model(&weapon->low, pictures), json_copy(weapon->sources));
        const char *low_tracks = text("%s/clips_low.bin", base);
        Buffer low_keys = {0};
        Json *moves = clips_json(row->id, &weapon->low_clips, weapon->low.joint_count, low_tracks, &low_keys);
        pack_add(pack, low_tracks, bytes_of(&low_keys), json_copy(weapon->sources));
        json_set(document, "low", JSON_NEW({"model", json_text(low_path)}, {"rig", rig_json(weapon, &weapon->low)}, {"clips", moves}));
    }
    const char *path = text("%s/weapon.json", base);
    pack_add(pack, path, json_write(document, false), json_copy(weapon->sources));
    Json *owner = JSON_NEW({"kind", json_text("weapon")}, {"id", json_text(row->id)});
    CueOwner voice = {.owner = owner, .sources = weapon->sources};
    for (size_t i = 0; i < weapon->cues.count; i++) {
        const WeaponCue *cue = &weapon->cues.items[i];
        bool shot = !strcmp(cue->cue, "fire") || !strcmp(cue->cue, "alt_fire");
        PUSH(&voice.wishes, (CueWish){cue->cue, cue->number, .near = row->suppressed && shot});
    }
    cues_add(pack, &voice, 1, find);
    return (WeaponEntry){row->id, row->title, path, row->pool, row->modes[1].pool};
}

static void check_file(const Pack *pack, const char *id, const char *path)
{
    NEED(pack_find(pack, path), "weapon %s names %s, which the pack does not hold", id, path);
}

/* How many rows of a list of clips have a name. */
static size_t clip_rows(const Json *list, const char *name)
{
    size_t out = 0;
    for (size_t i = 0; i < list->count; i++) {
        out += !strcmp(json_get_text(list->items[i], "name"), name);
    }
    return out;
}

/* One detail of the first person view: its model, its rig and its clips. */
static void check_view(const Pack *pack, const Json *view, const char *id)
{
    const Json *clips = json_get(view, "clips"), *list = json_get(clips, "clips");
    check_file(pack, id, json_get_text(view, "model"));
    check_file(pack, id, json_get_text(clips, "tracks"));
    Bytes keys = pack_bytes(pack, json_get_text(clips, "tracks"));
    size_t joints = json_get(json_get(view, "rig"), "joints")->count, frame = joints * 7 * sizeof(float);
    NEED(le32(keys, 8) == joints && le32(keys, 12) == list->count, "weapon %s: its tracks are not those of its joints and clips", id);
    for (size_t n = 0; n < NEEDED_CLIPS; n++) {
        size_t found = clip_rows(list, CLIPS[n]);
        NEED(found == 1, "weapon %s has %zu clips %s and not one", id, found, CLIPS[n]);
    }
    for (size_t i = 0; i < list->count; i++) {
        size_t end = (size_t)json_get_int(list->items[i], "offset") + (size_t)json_get_int(list->items[i], "frames") * frame;
        NEED(end <= keys.size, "weapon %s: the clip %s runs past its tracks", id, json_get_text(list->items[i], "name"));
    }
}

/* The view in low detail, which a weapon may leave out. The game may turn from one detail to the other in the middle of a clip, so each
 * clip stands in both. */
static void check_low(const Pack *pack, const Json *weapon, const char *id)
{
    const Json *low = json_find(weapon, "low");
    if (!low) {
        return;
    }
    check_view(pack, low, id);
    const Json *mine = json_get(json_get(low, "clips"), "clips"), *others = json_get(json_get(json_get(weapon, "high"), "clips"), "clips");
    for (size_t n = 0; n < COUNT(CLIPS); n++) {
        NEED(clip_rows(mine, CLIPS[n]) == clip_rows(others, CLIPS[n]), "weapon %s: the clip %s is not in both high and low", id, CLIPS[n]);
    }
}

/* The entry of a pool in the listing, or NULL. */
static const Json *declared(const Json *pools, const char *id)
{
    for (size_t i = 0; i < pools->count; i++) {
        if (!strcmp(json_get_text(pools->items[i], "id"), id)) {
            return pools->items[i];
        }
    }
    return nullptr;
}

static bool is_power(const Json *pool) { return pool && !strcmp(json_get_text(pool, "kind"), "power_pickup"); }

/* A projectile that turns comes back to the one who threw it. */
static bool comes_back(const Json *mode)
{
    return !strcmp(json_get_text(mode, "kind"), "projectile") && json_get_number(json_get(mode, "projectile"), "turn_rate") > 0;
}

/* Where the weapon stands and what feeds it. Its first mode says how it is used. */
static void check_use(const Json *weapon, const Json *pools, const char *id)
{
    const char *pool = json_get_text(weapon, "ammo_pool"), *group = json_get_text(weapon, "slot_group");
    const char *kind = json_get_text(json_get(weapon, "modes")->items[0], "kind");
    const Json *ammo = json_get(weapon, "ammo");
    bool counts = ammo_store(pool), melee = !strcmp(group, "melee"), thrown = !strcmp(group, "thrown");
    NEED(counts || !strcmp(pool, "none") || declared(pools, pool), "weapon %s: pack.json has no ammo pool %s", id, pool);
    NEED(melee || thrown || ammo_store(group) || !strcmp(group, "power") || declared(pools, group), "weapon %s: no group %s", id, group);
    NEED(counts == (json_find(ammo, "start") != nullptr) && counts == (json_find(ammo, "pickup") != nullptr),
         "weapon %s: its rounds do not fit the ammo pool %s", id, pool);
    NEED(!melee || !strcmp(kind, "melee"), "weapon %s: the group melee does not fit the kind %s", id, kind);
    NEED(!is_power(declared(pools, pool)) || !strcmp(group, "power") || is_power(declared(pools, group)),
         "weapon %s: the group %s puts a power weapon into a loadout", id, group);
    NEED(!thrown || flies(kind), "weapon %s: the group thrown does not fit the kind %s", id, kind);
    NEED(!json_get(weapon, "suppressed")->truth || !strcmp(kind, "hitscan"), "weapon %s: only a hitscan weapon is suppressed", id);
}

/* A mode beside the first one of its weapon. What is swung and what comes back has no mode of another kind. */
static void check_beside(const Json *weapon, const Json *mode, const char *id)
{
    const Json *first = json_get(weapon, "modes")->items[0], *flight = json_find(mode, "projectile");
    const char *kind = json_get_text(mode, "kind"), *leads = json_get_text(first, "kind");
    bool boomerang = comes_back(first), alone = boomerang || !strcmp(leads, "melee");
    NEED(!alone || !strcmp(kind, leads), "weapon %s: the kind %s does not fit the first mode %s", id, kind, leads);
    bool turns = flight && json_get_number(flight, "turn_rate") > 0;
    NEED(turns == (boomerang || !strcmp(kind, "homing")), "weapon %s: only a homing shot and a boomerang turn", id);
    bool flashes = json_find(mode, "muzzle_light") || json_find(mode, "muzzle_fx") || json_find(mode, "beam");
    NEED(!json_get(weapon, "suppressed")->truth || !flashes, "weapon %s: a flash gives the suppressed shot away", id);
}

/* How a body uses a mode. A melee mode says how it strikes, and what comes back to the hand was thrown. */
static void check_attack(const Json *mode, const char *id)
{
    const Json *attack = json_find(mode, "attack");
    const char *kind = json_get_text(mode, "kind"), *move = attack ? attack->text : "";
    bool thrown = !strcmp(move, "throw"), strikes = attack && !thrown;
    NEED(strikes == !strcmp(kind, "melee"), "weapon %s: a melee mode is a swing or a stab and no other mode is, not %s", id, attack ? move : "none");
    NEED(!thrown || flies(kind), "weapon %s: the kind %s throws nothing", id, kind);
    NEED(thrown || !comes_back(mode), "weapon %s: a boomerang is a throw", id);
}

static void check_mode(const Pack *pack, const Json *mode, const char *id, bool free)
{
    const char *kind = json_get_text(mode, "kind"), *trigger = json_get_text(mode, "trigger");
    const Json *flight = json_find(mode, "projectile");
    bool draws = !strcmp(trigger, "draw"), winds = draws || !strcmp(trigger, "spin") || !strcmp(trigger, "charge");
    NEED(flies(kind) == (flight != nullptr), "weapon %s: the kind %s does not fit its projectile", id, kind);
    NEED(strcmp(kind, "explosive") || json_find(mode, "splash"), "weapon %s: an explosive mode has no splash", id);
    NEED(strcmp(kind, "beam") || json_find(mode, "beam"), "weapon %s: a beam mode has no beam", id);
    NEED(winds == (json_get_number(mode, "windup") > 0), "weapon %s: the windup does not fit the trigger %s", id, trigger);
    NEED(!draws || flies(kind), "weapon %s: a draw is for a mode that throws a projectile", id);
    NEED(!free || !json_get_int(mode, "cost"), "weapon %s takes no ammunition and a shot costs some", id);
    if (flight) {
        check_file(pack, id, json_get_text(flight, "model"));
    }
}

/* What the second button does, and the second ammunition of an ammo_swap. Answers its pool, or none. */
static const char *check_second(const Pack *pack, const Json *weapon, const Json *pools, const char *id)
{
    const Json *modes = json_get(weapon, "modes"), *button = json_find(weapon, "second_button");
    NEED((button != nullptr) == (modes->count == 2), "weapon %s: second_button stands with two modes", id);
    bool swaps = button && !strcmp(button->text, "ammo_swap");
    const char *pool = json_get_text(weapon, "ammo_pool"), *out = "none";
    NEED(swaps == (json_find(weapon, "alt_ammo_icon") != nullptr), "weapon %s: alt_ammo_icon stands with ammo_swap", id);
    NEED(!swaps || (strcmp(pool, "none") && !json_get_int(json_get(weapon, "ammo"), "magazine")),
         "weapon %s: ammo_swap needs ammunition and no magazine", id);
    for (size_t i = 0; i < modes->count; i++) {
        const Json *named = json_find(modes->items[i], "ammo_pool");
        NEED((named != nullptr) == (swaps && i == 1), "weapon %s: ammo_pool stands in the second mode of an ammo_swap", id);
        out = named ? named->text : out;
    }
    if (!swaps) {
        return out;
    }
    check_file(pack, id, json_get_text(weapon, "alt_ammo_icon"));
    const Json *other = declared(pools, out);
    NEED(other && strcmp(out, pool), "weapon %s: the second ammunition is no other pool of pack.json", id);
    NEED(json_get_int(modes->items[1], "cost") <= json_get_int(other, "max"), "weapon %s: a shot costs more than %s holds", id, out);
    return out;
}

void weapon_check(const Pack *pack, const Json *pools, const char *id, const char *path, const char *used[static 2])
{
    static const char *const files[] = {"model_world", "menu_model", "icon", "alt_icon", "ammo_icon", "crosshair"};
    const Json *weapon = pack_json(pack, path), *modes = json_get(weapon, "modes");
    const Json *bot = json_get(weapon, "bot");
    NEED(!strcmp(json_get_text(weapon, "id"), id), "%s holds the weapon %s and not %s", path, json_get_text(weapon, "id"), id);
    for (size_t i = 0; i < COUNT(files); i++) {
        if (json_find(weapon, files[i])) {
            check_file(pack, id, json_get_text(weapon, files[i]));
        }
    }
    check_view(pack, json_get(weapon, "high"), id);
    check_low(pack, weapon, id);
    const char *pool = json_get_text(weapon, "ammo_pool");
    const Json *shared = declared(pools, pool);
    check_use(weapon, pools, id);
    used[0] = pool;
    used[1] = check_second(pack, weapon, pools, id);
    for (size_t i = 0; i < modes->count; i++) {
        check_mode(pack, modes->items[i], id, !strcmp(pool, "none"));
        check_beside(weapon, modes->items[i], id);
        check_attack(modes->items[i], id);
        NEED(!shared || json_find(modes->items[i], "ammo_pool") || json_get_int(modes->items[i], "cost") <= json_get_int(shared, "max"),
             "weapon %s: a shot costs more than %s holds", id, pool);
    }
    NEED(json_get_number(bot, "range_max") > json_get_number(bot, "range_min"), "weapon %s: a bot finds no range for it", id);
}
