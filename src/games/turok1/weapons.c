/* The weapons of the first game.
 *
 * The program numbers them 100 to 114, and the same number stands in slot 2 beside their first person model. Its code, and no table, says
 * which effect a shot starts and which sounds it plays, so a row here names them. The numbers of the effect come from slot 4: the numbers of
 * the effects, a row of 104 bytes for each and a row of 140 bytes for what a hit does. That row holds the harm for each of 14 surfaces as
 * floats, then two kinds of effects and the sounds. Flesh is surface 4 and a burst is surface 12.
 *
 * The motions 39 and 40 are the walk, 41 is idle, 42 to 44 the cuts of the knife, 45 and 46 the shot, 47 the raise, 48 the lower and 49 a
 * shot that is held. A clip plays 15 frames in a second. The cartridge has no picture of a weapon, so each one is drawn from its model.
 * Number 101 is the bow of the program without a model of its own: it is weapon 102 with plain arrows, and so is its row here.
 * The game has no split screen and a number has one first person model, so no weapon has a view in low detail. */
#include <math.h>

#include "core/sets.h"
#include "core/weapon.h"
#include "games/games.h"
#include "games/turok1/turok1.h"

enum { NUMBERS = 2, EFFECTS = 4, EFFECT = 104, HIT = 140, SURFACES = 14, FLESH = 4, BURST = 12, RATE = 15, TICKS = 15 };
enum { WALK_IDLE = 41, CUT = 42, SHOT = 45, SECOND_SHOT = 46, RAISE = 47, LOWER = 48, HELD_SHOT = 49 };
static const double EYE = TUROK1_VIEW_METRES;
enum { PROGRAM = 0x783690 }; /* the packed block of the program in the cartridge */

#define BRASS {255, 214, 140}
#define PLASMA {110, 200, 255}
#define FLAME {255, 130, 40}
#define STEEL {200, 210, 220}

/* Turns that lay a held model along +z. The other pickup models lie so on their own. */
#define FROM_THE_RIGHT {{0, 0.7071068, 0, 0.7071068}} /* its barrel points to the right of the holder */
#define BACKWARD {{0, 1, 0, 0}}                       /* its barrel points at the holder */
#define LEANING {{0, 0, -0.5735764, 0.8191520}}       /* a bow that lies nearly level before the eye */

static const Vec GRIP = {{0.5, 0.35, 0.25}}, HANDLE = {{0.5, 0.5, 0.15}},
                 NOCK = {{0.58, 0.28, 0.12}}; /* the end of the arrow, so that the bow stands in the left hand */
static const WeaponBot CLOSE = {0, 4, 1, 0}, SHORT = {0, 25, 1, 0.3}, MIDDLE = {3, 60, 1.2, 0.5}, LONG = {8, 120, 1.2, 0.6},
                       BLAST = {8, 60, 1, 0.8};

typedef struct {
    WeaponRow row;
    int pickup;          /* the number of its pickup model, or 0 */
    int fire, charge;    /* motions, 0 for no charge */
    int effects[2];
    int sounds[2], wind; /* of the modes and of a charge or spin */
    int found;           /* the sound of its pickup */
} Row;

static const Row ROWS_OF_THE_GAME[] = {
    {.row = {.view = 100, .id = "knife", .title = "Knife", .pool = "none", .group = "melee",
             .length = 0.4, .turn = NO_TURN,
             .grip = HANDLE, .colour = STEEL, .bot = CLOSE,
             .modes = {{.kind = "melee", .trigger = "auto", .attack = "swing", .damage = 35, .interval = 0.6, .range = 4, .kick = 0.02}}},
     .fire = CUT, .sounds = {44}},
    {.row = {.view = 102, .id = "bow", .title = "Bow", .pool = "arrows", .group = "arrows",
             .length = 1.2,
             .turn = LEANING, .grip = NOCK, .colour = STEEL, .bot = LONG,
             .modes = {{.kind = "projectile", .trigger = "draw", .factor = 5, .interval = 0.6, .windup = 0.6, .speed = 90, .range = 150,
                        .flight_size = 0.9}}},
     .fire = SECOND_SHOT, .charge = SHOT, .effects = {1}, .sounds = {13}, .wind = 12, .found = 386},
    {.row = {.view = 102, .id = "tek_bow", .title = "Tek Bow", .pool = "arrows", .group = "arrows", .second_button = "ammo_swap",
             .length = 1.2,
             .turn = LEANING, .grip = NOCK, .colour = FLAME, .bot = LONG,
             .modes = {{.kind = "projectile", .trigger = "draw", .factor = 5, .interval = 0.6, .windup = 0.6, .speed = 90, .range = 150,
                        .flight_size = 0.9},
                       {.kind = "explosive", .pool = "tek_arrows", .trigger = "draw", .damage = 30, .interval = 0.6, .windup = 0.6,
                        .splash = 60,
                        .splash_radius = 5, .speed = 90, .range = 150, .flight_size = 0.9}}},
     .fire = SECOND_SHOT, .charge = SHOT, .effects = {1, 194}, .sounds = {13, 13}, .wind = 12, .found = 386},
    {.row = {.view = 103, .id = "pistol", .title = "Pistol", .pool = "bullets", .group = "bullets",
             .start = 50, .pickup = 50, .length = 0.34,
             .turn = FROM_THE_RIGHT, .grip = GRIP, .colour = BRASS, .bot = MIDDLE,
             .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 1.3, .interval = 0.36, .range = 120, .pitch = 0.8, .kick = 0.02}}},
     .pickup = 409, .fire = SHOT, .effects = {2}, .sounds = {16}, .found = 386},
    {.row = {.view = 104, .id = "assault_rifle", .title = "Assault Rifle", .pool = "bullets", .group = "bullets",
             .start = 50, .pickup = 50,
             .length = 0.95, .turn = NO_TURN, .grip = GRIP, .colour = BRASS, .bot = MIDDLE,
             .modes = {{.kind = "hitscan", .trigger = "auto", .interval = 0.14, .spread = 1.2, .range = 140, .pitch = 0.7, .kick = 0.02}}},
     .pickup = 410, .fire = SHOT, .effects = {2}, .sounds = {17}, .found = 386},
    {.row = {.view = 105, .id = "pulse_rifle", .title = "Pulse Rifle", .pool = "energy", .group = "energy",
             .start = 40, .pickup = 40,
             .length = 0.95, .turn = BACKWARD, .grip = GRIP, .colour = PLASMA, .bot = MIDDLE,
             .modes = {{.kind = "projectile", .trigger = "auto", .interval = 0.16, .range = 140, .flight_size = 0.5, .pitch = 0.4,
                        .kick = 0.015}}},
     .pickup = 415, .fire = HELD_SHOT, .effects = {120}, .sounds = {19}, .found = 388},
    {.row = {.view = 106, .id = "shotgun", .title = "Shotgun", .pool = "bullets", .group = "bullets", .second_button = "ammo_swap",
             .start = 20, .pickup = 25, .length = 0.95,
             .turn = NO_TURN, .grip = GRIP, .colour = BRASS, .bot = SHORT,
             .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 2, .interval = 1, .spread = 4, .range = 60, .pitch = 2.5,
                        .kick = 0.06},
                       {.kind = "hitscan", .pool = "explosive_shells", .trigger = "auto", .damage = 25, .interval = 1, .splash = 40,
                        .splash_radius = 4, .pellets = 1,
                        .range = 80, .pitch = 3, .kick = 0.07}}},
     .pickup = 411, .fire = SHOT, .effects = {3, 195}, .sounds = {22, 22}, .found = 387},
    {.row = {.view = 107, .id = "auto_shotgun", .title = "Auto Shotgun", .pool = "bullets", .group = "bullets",
     .second_button = "ammo_swap",
             .start = 20, .pickup = 25,
             .length = 0.95, .turn = NO_TURN, .grip = GRIP, .colour = BRASS, .bot = SHORT,
             .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 1.6, .interval = 0.5, .spread = 4.5, .range = 60, .cost = 2,
                        .pitch = 2, .kick = 0.05},
                       {.kind = "hitscan", .pool = "explosive_shells", .trigger = "auto", .damage = 20, .interval = 0.5, .splash = 32,
                        .splash_radius = 4, .pellets = 1,
                        .range = 80, .pitch = 2.5, .kick = 0.06}}},
     .pickup = 412, .fire = SHOT, .effects = {3, 195}, .sounds = {21, 21}, .found = 387},
    {.row = {.view = 108, .id = "minigun", .title = "Minigun", .pool = "bullets", .group = "bullets",
             .start = 50, .pickup = 50,
             .length = 1.05, .turn = NO_TURN, .grip = GRIP, .colour = BRASS, .bot = MIDDLE,
             .modes = {{.kind = "hitscan", .trigger = "spin", .factor = 1.3, .interval = 0.07, .windup = 0.6, .spread = 1.6, .range = 120,
                        .pitch = 0.4, .kick = 0.02}}},
     .pickup = 413, .fire = HELD_SHOT, .effects = {303}, .sounds = {23}, .wind = 24, .found = 386},
    {.row = {.view = 109, .id = "grenade_launcher", .title = "Grenade Launcher", .pool = "explosives",
             .group = "explosives",
             .start = 5,
             .pickup = 5, .length = 0.85, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = BLAST,
             .modes = {{.kind = "explosive", .trigger = "single", .interval = 0.9, .splash = 70, .splash_radius = 7, .speed = 32, .life = 2,
                        .range = 80, .bounces = 4, .flight_size = 0.35, .pitch = 1.5, .kick = 0.05}}},
     .pickup = 414, .fire = SHOT, .effects = {4}, .sounds = {20}, .found = 390},
    {.row = {.view = 110, .id = "alien_weapon", .title = "Alien Weapon", .pool = "energy", .group = "energy",
             .start = 40, .pickup = 40,
             .length = 1, .turn = NO_TURN, .grip = GRIP, .colour = {90, 220, 60}, .bot = LONG,
             .modes = {{.kind = "projectile", .trigger = "auto", .factor = 2.4, .interval = 0.6, .pellets = 1, .range = 150, .cost = 3,
                        .flight_size = 0.8, .pitch = 1, .kick = 0.04}}},
     .pickup = 416, .fire = SHOT, .effects = {5}, .sounds = {25}, .found = 388},
    {.row = {.view = 112, .id = "quad_rocket_launcher", .title = "Quad Rocket Launcher", .pool = "explosives",
             .group = "explosives",
             .start = 5,
             .pickup = 5, .length = 1.1, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = BLAST,
             .modes = {{.kind = "explosive", .trigger = "single", .interval = 1.7, .splash = 24, .splash_radius = 5, .pellets = 4,
                        .spread = 1.5, .speed = 45, .life = 5, .range = 200, .cost = 2, .flight_size = 0.7, .pitch = 2, .kick = 0.06}}},
     .pickup = 417, .fire = SHOT, .effects = {116}, .sounds = {27}, .found = 392},
    {.row = {.view = 113, .id = "shockwave", .title = "Shockwave Weapon", .pool = "energy", .group = "energy",
             .start = 40, .pickup = 40,
             .length = 1, .turn = NO_TURN, .grip = GRIP, .colour = {90, 255, 255}, .bot = MIDDLE,
             .modes = {{.kind = "explosive", .trigger = "charge", .damage = 40, .interval = 0.8, .windup = 1.5, .splash = 60, .pellets = 1,
                        .splash_radius = 7, .life = 4, .range = 120, .cost = 8, .flight_size = 0.8, .pitch = 1.5, .kick = 0.05}}},
     .pickup = 418, .fire = SECOND_SHOT, .charge = SHOT, .effects = {117}, .sounds = {575}, .wind = 545, .found = 388},
    {.row = {.view = 111, .id = "fusion_cannon", .title = "Fusion Cannon", .pool = "super", .group = "super",
             .length = 1.2, .turn = NO_TURN, .grip = GRIP, .colour = {255, 250, 200}, .bot = {20, 120, 1, 0.5},
             .modes = {{.kind = "explosive", .trigger = "single", .damage = 100, .interval = 2.5, .splash = 200, .pellets = 1, .splash_radius = 14,
                        .speed = 50, .life = 5, .range = 200, .flight_size = 1.2, .pitch = 4, .kick = 0.1}}},
     .pickup = 419, .fire = SHOT, .effects = {6}, .sounds = {26}, .found = 388},
    {.row = {.view = 114, .id = "chronoscepter", .title = "Chronoscepter", .pool = "super", .group = "super",
             .length = 1.5, .turn = NO_TURN, .grip = GRIP, .colour = {90, 255, 255}, .bot = {10, 150, 1, 0.5},
             .modes = {{.kind = "explosive", .trigger = "charge", .damage = 100, .interval = 1.5, .windup = 0.8, .splash = 150,
                        .splash_radius = 12, .life = 4, .range = 250, .flight_size = 1.2, .pitch = 4, .kick = 0.1}}},
     .fire = SECOND_SHOT, .charge = SHOT, .effects = {310}, .sounds = {366}, .found = 206},
};

Turok1Arsenal turok1_arsenal(Pack *pack)
{
    const Source *source = pack->source;
    Spans root = spans(source->data, source_place(source, TUROK1.root));
    Span numbers = span_at(&root, NUMBERS, "bank"), effects = span_at(&root, EFFECTS, "bank");
    Turok1Arsenal out = {.pack = pack, .objects = layout_bank(&TUROK1, source, "objects"),
                         .numbers = rows(cut(source->data, numbers.start, numbers.end), 2),
                         .effects = members(cut(source->data, effects.start, effects.end)),
                         .pictures = {.pack = pack, .bank = layout_bank(&TUROK1, source, "pictures"),
                                      .slot = (int64_t)layout_slot(&TUROK1, "pictures"), .blends = true}};
    NEED(out.numbers.count == out.objects.count && out.effects.count == 3, "the numbers of the objects or the effects do not fit");
    return out;
}

typedef struct {
    Batches batches;
    int *parents;
    const char **joints;
    BytesList nodes, clips;
    Ints motions;
} Raw;

size_t turok1_object(const Turok1Arsenal *arsenal, int number)
{
    for (size_t i = 0; i < arsenal->numbers.count; i++) {
        if (be16(arsenal->numbers.items[i], 0) == (unsigned)number) {
            return i;
        }
    }
    fail("no object has the number %d", number);
}

static Raw read_object(const Turok1Arsenal *arsenal, int number, Json *sources)
{
    const Source *source = arsenal->pack->source;
    size_t object = turok1_object(arsenal, number);
    Span span = span_at(&arsenal->objects, object, "object");
    json_push(sources, SOURCE_SPAN(source, span.start, span.end, {"slot", 0}, {"index", (int64_t)object}));
    BytesList parts = members(cut(source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    Raw out = {.nodes = members(member(&geometry, 1))};
    out.parents = mem(out.nodes.count, sizeof *out.parents);
    out.joints = (const char **)mem(out.nodes.count, sizeof *out.joints);
    for (size_t i = 0; i < out.nodes.count; i++) {
        out.parents[i] = -1;
        out.joints[i] = text("joint_%02zu", i);
    }
    Ints used = {0};
    out.batches = turok1_nodes(nullptr, &out.nodes, out.parents, &used);
    for (size_t i = 0; i < out.batches.count; i++) {
        Skin *skin = &out.batches.items[i].skin;
        if (skin->texture != NO_TEXTURE) {
            Span at = span_at(&arsenal->pictures.bank, (size_t)skin->texture, "texture");
            skin->tinted = n64_is_grey(cut(source->data, at.start, at.end));
        }
    }
    if (plain(member(&parts, 2)).size > 8) {
        BytesList head = members(member(&parts, 0)), motions = rows(member(&head, 1), 4);
        out.clips = members(member(&parts, 2));
        for (size_t i = 0; i < motions.count; i++) {
            PUSH(&out.motions, be32s(motions.items[i], 0));
        }
    }
    return out;
}

static void add_clip(Weapon *weapon, const Raw *raw, const char *name, int motion)
{
    int clip = ints_index(&raw->motions, motion);
    NEED(clip >= 0, "%s has no motion %d", weapon->row->id, motion);
    Poses frames = turok1_clip(member(&raw->clips, (size_t)clip));
    for (size_t f = 0; f < frames.count; f++) {
        for (size_t i = 0; i < raw->nodes.count; i++) {
            frames.items[f][i] = weapon_place(frames.items[f][i], EYE);
        }
    }
    PUSH(&weapon->clips, (WeaponClip){name, frames, RATE});
}

/* A model with y up from one that was read as z up. The source world is left handed, so its z turns over and a face turns round. */
static void stand_up(WeaponMesh *still)
{
    for (size_t i = 0; i < still->batches.count; i++) {
        Batch *batch = &still->batches.items[i];
        for (size_t k = 0; k < batch->corner_count; k++) {
            Corner *corner = &batch->corners[k];
            corner->position = (Vec){{corner->position.v[0], -corner->position.v[2], -corner->position.v[1]}};
            corner->normal = (Vec){{corner->normal.v[0], -corner->normal.v[2], -corner->normal.v[1]}};
        }
        for (size_t k = 0; k < batch->faces.count; k++) {
            int *corners = batch->faces.items[k].corner, last = corners[2];
            corners[2] = corners[1];
            corners[1] = last;
        }
    }
}

/* The one node of such an object has no clip. */
WeaponMesh turok1_still(Turok1Arsenal *arsenal, const char *name, int number, double metres, Json *sources)
{
    Raw raw = read_object(arsenal, number, sources);
    Place *still = mem(raw.nodes.count, sizeof *still);
    for (size_t i = 0; i < raw.nodes.count; i++) {
        still[i].turn = NO_TURN;
    }
    WeaponMesh posed = weapon_mesh(name, &raw.batches, raw.joints, raw.parents, raw.nodes.count, still, metres, &arsenal->pictures);
    WeaponMesh out = weapon_still(&posed, nullptr);
    stand_up(&out);
    return out;
}

/* The rows of an effect that fly and hurt flesh. hits gets the sounds of a hit, each once. A row without a speed is a flash, but the rows of
 * an arrow have none either, since the draw of the bow gives it. They count when no row of the effect flies. */
static Shot read_shot(const Turok1Arsenal *arsenal, int effect, Ints *hits)
{
    BytesList numbers = rows(arsenal->effects.items[0], 4), all = rows(arsenal->effects.items[1], EFFECT),
              harm = rows(arsenal->effects.items[2], HIT);
    Shot out = {0};
    bool flies = false;
    for (size_t i = 0; i < numbers.count; i++) {
        flies = flies || (be32s(numbers.items[i], 0) == effect && be_half(all.items[i], 44) > 0);
    }
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < numbers.count; i++) {
            Bytes row = all.items[i];
            if (be32s(numbers.items[i], 0) != effect) {
                continue;
            }
            Bytes hit = member(&harm, be16(row, 2));
            double hurt = be_float(hit, 4 * FLESH), speed = be_half(row, 44);
            bool counts = speed > 0 || !flies;
            if (!pass) {
                out.damage = counts ? fmax(out.damage, hurt) : out.damage;
                for (size_t k = 0; k < SURFACES; k++) {
                    if (be16s(hit, 112 + 2 * k) > 0) {
                        PUSH(hits, be16s(hit, 112 + 2 * k));
                    }
                }
                continue;
            }
            if (!counts || hurt != out.damage) {
                continue;
            }
            out.pellets += (int)be16(row, 74);
            out.spread = fmax(out.spread, atan(fabs(be_half(row, 10)) / 2) * 180 / M_PI);
            out.speed = fmax(out.speed, speed * TUROK1_METRES);
            out.gravity = fmax(out.gravity, fmax(0, -be_half(row, 24) * TUROK1_METRES));
            out.life = fmax(out.life, be16(row, 78) / (double)TICKS);
            out.splash = fmax(out.splash, be_float(hit, 4 * BURST));
        }
    }
    ints_unique(hits);
    return out;
}

static void add_cue(Weapon *weapon, const char *cue, int sound)
{
    if (sound > 0) {
        PUSH(&weapon->cues, (WeaponCue){cue, sound});
    }
}

static Weapon read_weapon(Turok1Arsenal *arsenal, Bytes program, const Row *row)
{
    Weapon out = {.row = &row->row, .sources = json_list()};
    Raw raw = read_object(arsenal, row->row.view, out.sources);
    add_clip(&out, &raw, "idle", WALK_IDLE);
    add_clip(&out, &raw, "raise", RAISE);
    add_clip(&out, &raw, "lower", LOWER);
    add_clip(&out, &raw, "fire", row->fire);
    if (row->charge) {
        add_clip(&out, &raw, "charge", row->charge);
    }
    int idle = ints_index(&raw.motions, WALK_IDLE);
    out.view = weapon_mesh(text("%s_high", row->row.id), &raw.batches, raw.joints, raw.parents, raw.nodes.count,
                           turok1_clip(member(&raw.clips, (size_t)idle)).items[0], EYE, &arsenal->pictures);
    out.eye = turok1_view_eye(program, row->row.view);
    if (row->row.modes[1].kind) {
        add_clip(&out, &raw, "alt_fire", row->fire);
    }
    if (row->pickup) {
        out.held = turok1_still(arsenal, row->row.id, row->pickup, 1, out.sources); /* its length is set later */
    }
    static const char *const cues[] = {"fire", "alt_fire"};
    for (size_t i = 0; i < COUNT(row->effects) && row->row.modes[i].kind; i++) {
        Ints hits = {0};
        out.shots[i] = read_shot(arsenal, row->effects[i], &hits);
        add_cue(&out, cues[i], row->sounds[i]);
        for (size_t k = 0; !i && k < hits.count; k++) {
            add_cue(&out, row->row.modes[0].splash > 0 ? "explode" : "impact", hits.items[k]);
        }
    }
    add_cue(&out, row->charge ? "charge" : "spin_up", row->wind);
    add_cue(&out, "pickup", row->found);
    return out;
}

const WeaponRow *turok1_weapon_at(size_t index) { return index < COUNT(ROWS_OF_THE_GAME) ? &ROWS_OF_THE_GAME[index].row : nullptr; }

void turok1_weapons(Pack *pack, CueFinder find)
{
    Turok1Arsenal arsenal = turok1_arsenal(pack);
    WeaponEntries entries = {0};
    Bytes program = rnc_unpack(cut(pack->source->data, source_place(pack->source, PROGRAM), pack->source->data.size));
    for (size_t i = 0; i < COUNT(ROWS_OF_THE_GAME); i++) {
        Weapon weapon = read_weapon(&arsenal, program, &ROWS_OF_THE_GAME[i]);
        PUSH(&entries, weapon_write(pack, &arsenal.pictures, &weapon, find));
    }
    catalog_add_weapons(pack, &entries);
}
