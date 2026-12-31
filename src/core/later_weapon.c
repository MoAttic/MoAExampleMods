#include "core/later_weapon.h"

#include <math.h>

#include "core/files.h"
#include "core/later.h"

enum {
    OBJECTS = 0, NUMBERS = 2, PICTURES = 3, EFFECTS = 4, HUDS = 16, HUD_NUMBERS = 17, /* slots of the root set */
    EVENT = 28, EVENT_SOUND = 0, EVENT_EFFECT = 11,
    EFFECT = 60, SURFACES = 14, FLESH = 4,
    RAISE = 20000, LOWER = 20010, IDLE = 20100, CHARGE = 20200, FIRE = 20210, FIRE_LAST = 20240, DRY = 20249,
    TICKS = 15, /* effect times are counted in fifteenths of a second */
};
static const double EYE = 0.0004;     /* metres of a unit of a first person model */
static const double SHIFT = 10.24 / 0.1; /* units of a first person model for one of its shift */

static Bytes slot_bytes(const Source *source, const Spans *root, size_t slot)
{
    Span at = span_at(root, slot, "bank");
    return cut(source->data, at.start, at.end);
}

LaterArsenal later_arsenal(Pack *pack, const Layout *layout, bool meshes)
{
    const Source *source = pack->source;
    NEED(!strcmp(source->sha256, layout->sha256), "the layout of %s is made for another cartridge", layout->pack);
    Spans root = spans(source->data, layout->root);
    LaterArsenal out = {.pack = pack, .layout = layout, .meshes = meshes,
                        .objects = spans(source->data, span_at(&root, OBJECTS, "bank").start),
                        .huds = spans(source->data, span_at(&root, HUDS, "bank").start),
                        .numbers = rows(slot_bytes(source, &root, NUMBERS), 2),
                        .hud_numbers = rows(slot_bytes(source, &root, HUD_NUMBERS), 4),
                        .effects = members(slot_bytes(source, &root, EFFECTS)),
                        .pictures = {.pack = pack, .bank = spans(source->data, span_at(&root, PICTURES, "bank").start), .slot = PICTURES,
                                     .blends = true}};
    NEED(out.numbers.count == out.objects.count && out.hud_numbers.count == out.huds.count && out.effects.count == 3,
         "the numbers of the objects, HUD pictures or effects do not match their banks");
    for (size_t i = 0; i < out.effects.count; i++) {
        out.effects.items[i] = plain(out.effects.items[i]);
    }
    for (size_t i = 0; i < out.pictures.bank.count; i++) {
        Span span = out.pictures.bank.items[i];
        if (n64_is_grey(cut(source->data, span.start, span.end))) {
            PUSH(&out.grey, (int)i);
        }
    }
    return out;
}

/* An object as the cartridge holds it. What flies and what lies on the ground may have no joint. */
typedef struct {
    Batches batches;
    int *parents;
    const char **joints;
    size_t joint_count;
    Bytes clips;
    Ints motions; /* of each clip */
} Raw;

static Raw read_object(const LaterArsenal *arsenal, size_t object, Json *sources)
{
    const Source *source = arsenal->pack->source;
    Span span = span_at(&arsenal->objects, object, "object");
    json_push(sources, SOURCE_SPAN(source, span.start, span.end, {"slot", OBJECTS}, {"index", (int64_t)object}));
    BytesList parts = members(cut(source->data, span.start, span.end)), geometry = members(member(&parts, 1)), commands, nodes;
    BytesList first = members(member(&geometry, 0));
    N64Vertices block = n64_vertices(plain(member(&first, 0)), arsenal->layout->planes);
    if (arsenal->meshes) {
        commands = members(member(&geometry, 1));
        nodes = first.count > 4 ? rows(member(&first, 4), 112) : (BytesList){0};
    } else {
        BytesList variants = members(member(&geometry, 2));
        BytesList boxed = geometry.count > 3 ? members(member(&geometry, 3)) : (BytesList){0};
        commands = members(member(&variants, 0));
        nodes = (BytesList){mem(boxed.count, sizeof(Bytes)), boxed.count};
        for (size_t i = 0; i < boxed.count; i++) {
            BytesList node = members(boxed.items[i]);
            nodes.items[i] = plain(member(&node, 1));
        }
    }
    Raw out = {.batches = n64_batches(&block, &commands, arsenal->layout->flag_word, arsenal->layout->colour_word, &arsenal->grey),
               .joint_count = nodes.count, .parents = mem(nodes.count, sizeof *out.parents),
               .joints = (const char **)mem(nodes.count, sizeof *out.joints), .clips = plain(member(&parts, 2))};
    for (size_t i = 0; i < nodes.count; i++) {
        unsigned parent = u8(nodes.items[i], 100);
        out.parents[i] = parent == 0xFF ? -1 : (int)parent;
        out.joints[i] = text("joint_%02zu", i);
    }
    if (out.clips.size > 8) {
        BytesList head = members(member(&parts, 0)), motions = rows(member(&head, 1), 4);
        for (size_t i = 0; i < motions.count; i++) {
            PUSH(&out.motions, be32s(motions.items[i], 0));
        }
    }
    return out;
}

size_t later_object(const LaterArsenal *arsenal, int number)
{
    for (size_t i = 0; i < arsenal->numbers.count; i++) {
        if (be16(arsenal->numbers.items[i], 0) == (unsigned)number) {
            return i;
        }
    }
    fail("no object has the number %d", number);
}

int later_number(const LaterArsenal *arsenal, size_t object) { return (int)be16(member(&arsenal->numbers, object), 0); }

static bool has_object(const LaterArsenal *arsenal, int number)
{
    bool out = false;
    for (size_t i = 0; number > 0 && i < arsenal->numbers.count; i++) {
        out = out || be16(arsenal->numbers.items[i], 0) == (unsigned)number;
    }
    return out;
}

/* The place of the first clip with a motion number in a range, or -1. */
static int clip_with(const Raw *raw, int low, int high)
{
    for (int number = low; number <= high; number++) {
        int at = ints_index(&raw->motions, number);
        if (at >= 0) {
            return at;
        }
    }
    return -1;
}

/* The clip that puts the weapon away. The Spear of the third game gives it the number of the raise too, and there the raise stands first. */
static int lower_clip(const Raw *raw)
{
    int at = clip_with(raw, LOWER, LOWER);
    for (size_t i = raw->motions.count; at < 0 && i-- > 0;) {
        at = raw->motions.items[i] == RAISE && (int)i != clip_with(raw, RAISE, RAISE) ? (int)i : -1;
    }
    return at;
}

static BytesList clip_parts(const Raw *raw, int clip)
{
    BytesList clips = members(raw->clips);
    return members(member(&clips, (size_t)clip));
}

static double clip_rate(const Raw *raw, int clip)
{
    BytesList parts = clip_parts(raw, clip), head = members(member(&parts, 3));
    double out = be_float(plain(member(&head, 0)), 8);
    NEED(out >= 1 && out <= 240, "a clip plays %g frames in a second", out);
    return out;
}

static BytesList clip_events(const Raw *raw, int clip)
{
    BytesList parts = clip_parts(raw, clip);
    return rows(member(&parts, 4), EVENT);
}

static int first_sound(const Raw *raw, int clip)
{
    BytesList events = clip < 0 ? (BytesList){0} : clip_events(raw, clip);
    for (size_t i = 0; i < events.count; i++) {
        if (be16(events.items[i], 2) == EVENT_SOUND) {
            return be32s(events.items[i], 20);
        }
    }
    return -1;
}

static Poses read_clip(const Raw *raw, int clip, double metres)
{
    ClipRow row = {"", clip};
    Poses out = later_clips(raw->clips, &row, 1)->frames;
    for (size_t f = 0; f < out.count; f++) {
        for (size_t i = 0; i < raw->joint_count; i++) {
            out.items[f][i] = weapon_mirrored(weapon_place(out.items[f][i], metres));
        }
    }
    return out;
}

/* The rest pose of a raw object: the first frame of a clip, or no offset at all for an object without clips. */
static const Place *raw_rest(const Raw *raw, int clip)
{
    if (clip < 0) {
        Place *still = mem(raw->joint_count, sizeof *still);
        for (size_t i = 0; i < raw->joint_count; i++) {
            still[i].turn = NO_TURN;
        }
        return still;
    }
    ClipRow row = {"", clip};
    return later_clips(raw->clips, &row, 1)->frames.items[0];
}

WeaponMesh later_still(LaterArsenal *arsenal, const char *name, size_t object, double metres, Json *sources)
{
    Raw raw = read_object(arsenal, object, sources);
    WeaponMesh posed = weapon_mesh(name, &raw.batches, raw.joints, raw.parents, raw.joint_count,
                                   raw_rest(&raw, raw.clips.size > 8 ? 0 : -1), metres, &arsenal->pictures);
    return weapon_still(&posed, nullptr);
}

/* The rows of an effect in the bank. */
static BytesList effect_rows(const LaterArsenal *arsenal, int effect)
{
    BytesList numbers = rows(arsenal->effects.items[1], 4), all = rows(arsenal->effects.items[2], EFFECT);
    BytesList out = {mem(numbers.count, sizeof(Bytes)), 0};
    NEED(numbers.count == all.count, "the effects and their numbers do not match");
    for (size_t i = 0; i < numbers.count; i++) {
        if (be32s(numbers.items[i], 0) == effect) {
            out.items[out.count++] = all.items[i];
        }
    }
    return out;
}

/* The structures of the pool that a row names, by the byte of their offset. */
enum { IMPACT = 0x18, DIRECTION = 0x28, MOTION = 0x30, PARAMS = 0x38, EFFECT_SOUND = 0x0C };

static double hurt_of(Bytes pool, Bytes row) { return u8(pool, be32(row, IMPACT) + 8 * FLESH + 2); }

Shot later_shot(const LaterArsenal *arsenal, int effect)
{
    Bytes pool = arsenal->effects.items[0];
    BytesList found = effect_rows(arsenal, effect);
    Shot out = {0};
    for (size_t i = 0; i < found.count; i++) {
        /* a flash or a puff of smoke hurts nobody, and a hurt over 127 is a flag of another kind */
        out.damage = hurt_of(pool, found.items[i]) < 128 ? fmax(out.damage, hurt_of(pool, found.items[i])) : out.damage;
    }
    for (size_t i = 0; i < found.count; i++) {
        size_t impact = be32(found.items[i], IMPACT), direction = be32(found.items[i], DIRECTION);
        size_t motion = be32(found.items[i], MOTION), params = be32(found.items[i], PARAMS);
        if (hurt_of(pool, found.items[i]) != out.damage) {
            continue;
        }
        out.pellets += u8(pool, params + 6);
        /* the direction of a pellet is a base and a reach for each axis, and the reach is the whole width of the cone */
        double reach = fmax(fabs(be_half(pool, direction + 2)), fabs(be_half(pool, direction + 6)));
        out.spread = fmax(out.spread, atan(reach / 2) * 180 / M_PI);
        out.speed = fmax(out.speed, fabs(be_half(pool, motion + 4)) * LATER_METRES);
        out.gravity = fmax(out.gravity, fmax(0, -be_half(pool, motion) * LATER_METRES));
        out.life = fmax(out.life, be16s(pool, params) / (double)TICKS);
        size_t burst = impact + 8 * FLESH + 4; /* a half word. Where nobody read its scale, the high byte stands for world units */
        double radius = (arsenal->splash_scale > 0 ? be16(pool, burst) * arsenal->splash_scale : u8(pool, burst)) * LATER_METRES;
        if (radius > 0) {
            out.splash = out.damage;
            out.splash_radius = fmax(out.splash_radius, radius);
        }
    }
    return out;
}

int later_effect_sound(const LaterArsenal *arsenal, int effect)
{
    BytesList found = effect_rows(arsenal, effect);
    for (size_t i = 0; i < found.count; i++) {
        int sound = be16s(found.items[i], EFFECT_SOUND);
        if (sound > 1) {
            return sound;
        }
    }
    return -1;
}

int later_fire_sound(const LaterArsenal *arsenal, int effect, int clip_sound)
{
    int own = later_effect_sound(arsenal, effect);
    return own > 0 ? own : clip_sound;
}

/* The sounds of a hit on each surface, each once. */
static Ints effect_hits(const LaterArsenal *arsenal, int effect)
{
    Bytes pool = arsenal->effects.items[0];
    BytesList found = effect_rows(arsenal, effect);
    Ints out = {0};
    for (size_t i = 0; i < found.count; i++) {
        for (size_t k = 0; k < SURFACES; k++) {
            int sound = be16s(pool, be32(found.items[i], IMPACT) + 0xA8 + 2 * k);
            if (sound > 3) {
                PUSH(&out, sound);
            }
        }
    }
    ints_unique(&out);
    return out;
}

/* The time from shot to shot while the trigger is held: the fire clip over the frames that start an effect which hurts. */
static double interval_of(const LaterArsenal *arsenal, const Raw *raw, int clip, int effect, size_t frames)
{
    BytesList events = clip_events(raw, clip);
    Ints shots = {0};
    for (size_t i = 0; i < events.count; i++) {
        if (be16(events.items[i], 2) != EVENT_EFFECT) {
            continue;
        }
        int value = be32s(events.items[i], 20);
        if (value == effect || later_shot(arsenal, value).damage > 0) {
            PUSH(&shots, be16(events.items[i], 0));
        }
    }
    ints_unique(&shots);
    double seconds = fmax((double)frames - 1, 1) / clip_rate(raw, clip);
    return seconds / (double)(shots.count ? shots.count : 1);
}

Bytes later_hud(Bytes set)
{
    Bytes body = plain(set);
    size_t frames = be16(body, 0), at = be32(body, 8);
    bool plain_light = u8(body, 12);
    NEED(frames, "a HUD picture has no frame");
    size_t columns = be16(body, at), lines = be16(body, at + 2), width = be16(body, at + 4), height = be16(body, at + 6);
    NEED(columns && lines && width && height && width <= 512 && height <= 512, "a HUD picture of %zu by %zu is not known", width, height);
    uint8_t *out = mem(width * height, 4);
    size_t y = 0;
    at += 8;
    for (size_t row = 0; row < lines; row++) {
        size_t x = 0, tall = 0;
        for (size_t column = 0; column < columns; column++) {
            size_t w = be32(body, at), h = be32(body, at + 4), colour = at + 8, light = plain_light ? colour : colour + 2 * w * h;
            for (size_t i = 0; i < w * h; i++) {
                size_t to_x = x + i % w, to_y = y + i / w;
                unsigned byte = u8(body, light + i / 2), level = (i % 2 ? byte & 15 : byte >> 4) * 17;
                if (to_x >= width || to_y >= height) {
                    continue;
                }
                uint8_t *pixel = out + 4 * (to_y * width + to_x);
                memset(pixel, 255, 3);
                if (!plain_light) {
                    n64_rgba(be16(body, colour + 2 * i), pixel);
                }
                pixel[3] = (uint8_t)level;
            }
            at = light + (w * h + 1) / 2;
            x += w;
            tall = h > tall ? h : tall;
        }
        y += tall;
    }
    return png_write(width, height, out);
}

const char *later_hud_path(LaterArsenal *arsenal, int number)
{
    const Source *source = arsenal->pack->source;
    for (size_t i = 0; number > 0 && i < arsenal->hud_numbers.count; i++) {
        if (be32s(arsenal->hud_numbers.items[i], 0) != number) {
            continue;
        }
        const char *path = text("images/%s/hud_%04d.png", arsenal->pack->id, number);
        if (!pack_find(arsenal->pack, path)) {
            Span span = arsenal->huds.items[i];
            pack_add_from(arsenal->pack, path, later_hud(cut(source->data, span.start, span.end)),
                          SOURCE_SPAN(source, span.start, span.end, {"slot", HUDS}, {"index", (int64_t)i}));
        }
        return path;
    }
    return nullptr;
}

static void add_clip(Weapon *weapon, const Raw *raw, const char *name, int clip)
{
    if (clip >= 0 && !weapon_clip(&weapon->clips, name)) {
        PUSH(&weapon->clips, (WeaponClip){name, read_clip(raw, clip, EYE), clip_rate(raw, clip)});
    }
}

static void add_cue(Weapon *weapon, const char *cue, int sound)
{
    if (sound > 0) {
        PUSH(&weapon->cues, (WeaponCue){cue, sound});
    }
}

static void add_flight(LaterArsenal *arsenal, Weapon *weapon, size_t mode)
{
    const ModeRow *row = &weapon->row->modes[mode];
    if (!row->kind || !row->flight_object) {
        return;
    }
    static const Vec middle = {{0.5, 0.5, 0.5}};
    WeaponMesh *shot = mem(1, sizeof *shot);
    size_t object = row->flight_object == FIRST_OBJECT ? 0 : (size_t)row->flight_object;
    *shot = later_still(arsenal, text("%s_shot%zu", weapon->row->id, mode + 1), object, LATER_METRES, weapon->sources);
    weapon_settle(shot, NO_TURN, weapon_flight_length(row), middle);
    weapon->flights[mode] = shot;
}

static void add_cues(const LaterArsenal *arsenal, Weapon *weapon, const Raw *raw, const LaterRecord *record, int fire)
{
    static const char *const cues[] = {"fire", "alt_fire"};
    int effects[] = {record->effect, record->alt_effect};
    add_cue(weapon, "raise", first_sound(raw, clip_with(raw, RAISE, RAISE)));
    add_cue(weapon, "lower", first_sound(raw, lower_clip(raw)));
    add_cue(weapon, "pickup", record->found);
    add_cue(weapon, "charge", weapon_clip(&weapon->clips, "charge") ? first_sound(raw, clip_with(raw, CHARGE, CHARGE)) : -1);
    for (size_t i = 0; i < COUNT(cues) && weapon->row->modes[i].kind; i++) {
        add_cue(weapon, cues[i], later_fire_sound(arsenal, effects[i], first_sound(raw, fire)));
        bool bursts = weapon->row->modes[i].splash > 0 || weapon->shots[i].splash > 0;
        Ints hits = effect_hits(arsenal, effects[i]);
        for (size_t k = 0; !i && k < hits.count; k++) {
            add_cue(weapon, bursts ? "explode" : "impact", hits.items[k]);
        }
    }
}

int later_low_model(int full, int light) { return full > 0 && light != full ? light : -1; }

/* The clip of an object that a weapon calls by a name, or -1. */
static int clip_named(const Raw *raw, const char *name)
{
    if (!strcmp(name, "idle")) {
        return clip_with(raw, IDLE, IDLE);
    }
    if (!strcmp(name, "raise")) {
        return clip_with(raw, RAISE, RAISE);
    }
    if (!strcmp(name, "lower")) {
        return lower_clip(raw);
    }
    if (!strcmp(name, "empty")) {
        return clip_with(raw, DRY, DRY);
    }
    if (!strcmp(name, "charge")) {
        return clip_with(raw, CHARGE, CHARGE);
    }
    return clip_with(raw, FIRE, FIRE_LAST); /* fire and alt_fire */
}

/* The second model of a weapon with its own joints and its own motions, under the names of the clips of the first. It has fewer of them,
 * and its idle stands for one that it lacks. */
static void add_low_view(LaterArsenal *arsenal, const LaterRecord *record, Weapon *weapon)
{
    Raw raw = read_object(arsenal, later_object(arsenal, record->low), weapon->sources);
    int idle = clip_named(&raw, "idle");
    NEED(idle >= 0, "the model %d in low detail has no idle clip", record->low);
    weapon->low = weapon_mesh(text("%s_low", weapon->row->id), &raw.batches, raw.joints, raw.parents, raw.joint_count,
                              raw_rest(&raw, idle), EYE, &arsenal->pictures);
    for (size_t i = 0; i < weapon->clips.count; i++) {
        const char *name = weapon->clips.items[i].name;
        int clip = clip_named(&raw, name);
        clip = clip >= 0 ? clip : idle;
        PUSH(&weapon->low_clips, (WeaponClip){name, read_clip(&raw, clip, EYE), clip_rate(&raw, clip)});
    }
}

void later_stand(Weapon *weapon, const double shift[static 3])
{
    if (!weapon->held.batches.count) { /* a weapon without a pickup is held as the program keeps it */
        weapon->held = weapon_still(&weapon->view, &weapon->arms);
    }
    weapon_mirror(&weapon->view); /* the record shifts it to the right along +x, and +x of a view is to the left */
    if (weapon->low.batches.count) {
        weapon_mirror(&weapon->low);
    }
    weapon->eye = (Vec){{-shift[0] * SHIFT * EYE, -shift[1] * SHIFT * EYE, shift[2] * SHIFT * EYE}};
}

Weapon later_weapon(LaterArsenal *arsenal, const LaterRecord *record, const WeaponRow *row)
{
    Weapon out = {.row = row, .sources = json_list()};
    Raw raw = read_object(arsenal, later_object(arsenal, record->view), out.sources);
    int idle = clip_with(&raw, IDLE, IDLE), fire = clip_with(&raw, FIRE, FIRE_LAST);
    NEED(idle >= 0 && fire >= 0, "the weapon %d has no idle or no fire clip", record->view);
    out.view = weapon_mesh(text("%s_high", row->id), &raw.batches, raw.joints, raw.parents, raw.joint_count, raw_rest(&raw, idle), EYE,
                           &arsenal->pictures);
    add_clip(&out, &raw, "idle", idle);
    add_clip(&out, &raw, "raise", clip_with(&raw, RAISE, RAISE));
    add_clip(&out, &raw, "lower", lower_clip(&raw));
    add_clip(&out, &raw, "fire", fire);
    add_clip(&out, &raw, "empty", clip_with(&raw, DRY, DRY));
    if (!strcmp(row->modes[0].trigger, "charge")) {
        add_clip(&out, &raw, "charge", clip_with(&raw, CHARGE, CHARGE));
    }
    if (row->modes[1].kind) {
        add_clip(&out, &raw, "alt_fire", fire);
    }
    out.arms = (WeaponArms){row->hands, arsenal->arms, arsenal->arm_count};
    if (!row->holds_view && has_object(arsenal, record->pickup)) {
        out.held = later_still(arsenal, row->id, later_object(arsenal, record->pickup), LATER_METRES, out.sources);
    }
    if (has_object(arsenal, record->low)) {
        add_low_view(arsenal, record, &out);
    }
    later_stand(&out, record->shift);
    out.icon = later_hud_path(arsenal, record->icon);
    out.crosshair = later_hud_path(arsenal, record->crosshair);
    const int effects[] = {record->effect, record->alt_effect};
    for (size_t i = 0; i < COUNT(effects) && row->modes[i].kind; i++) {
        size_t frames = weapon_clip(&out.clips, "fire")->frames.count;
        out.shots[i] = later_shot(arsenal, effects[i]);
        out.shots[i].cost = record->cost;
        out.shots[i].interval = interval_of(arsenal, &raw, fire, effects[i], frames);
        add_flight(arsenal, &out, i);
    }
    add_cues(arsenal, &out, &raw, record, fire);
    return out;
}
