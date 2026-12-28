/* The pack of the first game: Turok 1 Level 1, cartridge archive 4, as the Frag arena l01 and the swimming arena l01-pools, the boss
 * rooms of the archives 48, 49, 3 and 0, and the player character. */
#include "games/turok1/turok1.h"

#include "core/clip_patch.h"
#include "core/light_level.h"
#include "core/light_rig.h"
#include "core/number.h"
#include "core/seeds.h"
#include "games/games.h"

const Layout TUROK1 = {
    .pack = "turok1",
    .title = "Turok: Dinosaur Hunter",
    .sha256 = "0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44",
    .root = 0x1F00,
    .slots = {{"objects", 0}, {"actors", 1}, {"pictures", 3}, {"sounds", 5}, {"levels", 6}, {"warps", 8}, {"songs", 9}, {"numbers", 10}},
    .planes = true,
    .colour_word = 2,
};

/* The songs are the members of slot 9 of the root set at start, and slot 10 holds their numbers. A song has no header, so it names
 * no fade. */
static Songs read_songs(const Source *source, size_t start)
{
    enum { FADE_MS = 1000 };
    Spans root = spans(source->data, start);
    Span numbers_at = span_at(&root, layout_slot(&TUROK1, "numbers"), "bank");
    BytesList numbers = rows(cut(source->data, numbers_at.start, numbers_at.end), 4);
    Spans found = spans(source->data, span_at(&root, layout_slot(&TUROK1, "songs"), "bank").start);
    NEED(numbers.count == found.count, "the song numbers and the songs do not match");
    Songs out = {0};
    for (size_t i = 0; i < found.count; i++) {
        Span at = found.items[i];
        PUSH(&out, (Song){(int)be32(numbers.items[i], 0), plain(cut(source->data, at.start, at.end)), FADE_MS,
                          SOURCE_SPAN(source, at.start, at.end, {"slot", 9}, {"index", (int64_t)i})});
    }
    return out;
}

const TurokArena TUROK1_ARENAS[TUROK1_ARENA_COUNT] = {
    {"l01", "Hub Ruins", 4, false, 158},
    {"l01-pools", "Hub Ruins Pools", 4, true, -1},
    {"l03-boss", "Level 3 Boss Room", 48, false, -1},
    {"l05-boss", "Level 5 Boss Room", 49, false, -1},
    {"l08-boss", "Level 8 Boss Room", 3, false, -1},
    {"l08-final", "Level 8 Final Room", 0, false, -1},
};
static const SongLevels LEVELS[] = {{"l01", 4, 4},      {"l01-pools", 4, 4}, {"l03-boss", 48, 48},
                                    {"l05-boss", 49, 49}, {"l08-boss", 3, 3},  {"l08-final", 0, 0}};
/* Each boss song was mixed from the instruments of the pack and set to the level of song 0. */
static const SongGain GAINS[] = {{0, 0.87}, {3, 0.45}, {5, 0.42}, {9, 0.34}};
const Score TUROK1_SCORE = {.bank = {0x626DD0, 0, 0x628350}, .start = 0x1F00, .songs = read_songs, .region = 0x44,
                            .levels = LEVELS, .level_count = COUNT(LEVELS), .gains = GAINS, .gain_count = COUNT(GAINS)};

static bool inside(Vec at, const Box *box)
{
    return !box || (box->low_x <= at.v[0] && at.v[0] <= box->high_x && box->low_z <= at.v[2] && at.v[2] <= box->high_z);
}

static Json *metres(Vec at)
{
    double out[3];
    for (int k = 0; k < 3; k++) {
        out[k] = rounded(at.v[k] * TUROK1_METRES, 4);
    }
    return json_floats(out, 3);
}

/* Starts are warps. Lists keep source order, so an overlay names a source placement by list and number. */
static Json *level_document(const char *id, const char *base, Json *surfaces, Json *ladders, const Level *level, const Warps *warps,
                            const Box *box)
{
    Json *starts = json_list(), *instances = json_list(), *pickups = json_list();
    for (size_t i = 0; i < warps->count; i++) {
        const Warp *warp = &warps->items[i];
        if (inside(warp->at, box)) {
            json_push(starts, JSON_NEW({"source", json_int(warp->source)}, {"position", metres(warp->at)},
                                       {"yaw", json_float(rounded(warp->yaw, 5))}));
        }
    }
    for (size_t i = 0; i < level->instances.count; i++) {
        const Thing *thing = &level->instances.items[i];
        const double *scale = thing->scale.v;
        if (inside(thing->at, box)) {
            Json *size = json_floats((double[]){rounded(scale[0], 5), rounded(scale[1], 5), rounded(scale[2], 5)}, 3);
            json_push(instances, JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)},
                                          {"position", metres(thing->at)}, {"scale", size}));
        }
    }
    for (size_t i = 0; i < level->pickups.count; i++) {
        const Thing *thing = &level->pickups.items[i];
        if (inside(thing->at, box)) {
            json_push(pickups, JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)},
                                        {"position", metres(thing->at)},
                                        {"radius", json_float(rounded(thing->radius * TUROK1_METRES, 4))}));
        }
    }
    return JSON_NEW({"schema", json_text("motech.level/1")}, {"name", json_text(id)},
                    {"geometry", json_text(text("%s/level.glb", base))}, {"collision", json_text(text("%s/collision.bin", base))},
                    {"surfaces", surfaces}, {"starts", starts}, {"instances", instances}, {"pickups", pickups}, {"ladders", ladders});
}

static Arena add_arena(Pack *pack, Library *library, const Level *level, const Warps *warps, const TurokArena *arena)
{
    Box cut_box, *box = nullptr;
    const uint8_t *chosen = nullptr;
    if (arena->pools) {
        chosen = level_pools(level, &cut_box);
        box = &cut_box;
    }
    const Placement **placements = (const Placement **)mem(level->placements.count, sizeof *placements);
    size_t count = 0;
    for (size_t i = 0; i < level->placements.count; i++) {
        if (inside(level->placements.items[i].at, box)) {
            placements[count++] = &level->placements.items[i];
        }
    }
    const char *base = text("levels/%s/%s", pack->id, arena->id);
    Ints objects = {0};
    Json *sources = json_list(), *own = json_list(), *surfaces, *ladders;
    Bytes model = level_model(library, placements, count, &objects);
    json_push(sources, level->source);
    json_push(sources, level->actor_source);
    ints_unique(&objects);
    for (size_t i = 0; i < objects.count; i++) {
        json_push(sources, library_object(library, objects.items[i])->source);
    }
    pack_add(pack, text("%s/level.glb", base), model, sources);
    Vec home = {0};
    if (arena->island >= 0) {
        NEED((size_t)arena->island < level->pickups.count, "%s: there is no pickup %d", arena->id, arena->island);
        home = vec_scaled(level->pickups.items[arena->island].at, TUROK1_METRES);
    }
    Bytes collision = level_collision(level, chosen, arena->island >= 0 ? &home : nullptr, &surfaces, &ladders);
    pack_add_from(pack, text("%s/collision.bin", base), collision, level->source);
    json_push(own, level->source);
    json_push(own, warps->source);
    const char *path = text("%s/level.json", base);
    pack_add(pack, path, json_write(level_document(arena->id, base, surfaces, ladders, level, warps, box), false), own);
    return (Arena){.id = arena->id, .title = arena->title, .level = path};
}

static CueSounds find_cue(Pack *pack, int64_t number);

static void convert(Pack *pack)
{
    Library library = library_open(pack);
    Arenas arenas = {0};
    Level level;
    Warps warps;
    for (size_t i = 0; i < TUROK1_ARENA_COUNT; i++) {
        const TurokArena *arena = &TUROK1_ARENAS[i];
        if (!i || arena->archive != TUROK1_ARENAS[i - 1].archive) { /* the arenas of one archive stand together */
            level = level_read(pack->source, (size_t)arena->archive);
            warps = warps_read(pack->source, (size_t)arena->archive);
            level_close_rows(&level, &library);
        }
        PUSH(&arenas, add_arena(pack, &library, &level, &warps, arena));
    }
    music_add(pack, &TUROK1, &TUROK1_SCORE, &arenas);
    Fighter fighters[TUROK1_FIGHTERS];
    turok1_fighters(pack, fighters);
    catalog_add(pack, "rompack", TUROK1.title, fighters, TUROK1_FIGHTERS, &arenas);
    turok1_weapons(pack, find_cue);
}

/* A sound number is a key of slot 5: a set of a key table and, for each key, a table of 32 byte layers. A layer starts with the sound of
 * the bank and holds its pitch at byte 20, in cents, as the upper half of a float. Only the first layer is played here. The random
 * pitch of this game is not decoded, so its swing is 0. */
static CueSounds find_cue(Pack *pack, int64_t number)
{
    Bank bank = bank_open_effects(pack->source, (BankPlace){0x667230, 0, 0x672500});
    Span at = layout_span(&TUROK1, pack->source, "sounds");
    BytesList parts = members(cut(pack->source->data, at.start, at.end));
    BytesList keys = rows(member(&parts, 0), 4), found = members(member(&parts, 1));
    NEED(keys.count == found.count, "the sound keys and their layers do not match");
    for (size_t i = keys.count; i-- > 0;) {
        if (be32(keys.items[i], 0) != number) {
            continue;
        }
        BytesList layers = rows(found.items[i], 32);
        Voices voices = {0};
        if (layers.count) {
            PUSH(&voices, (Voice){.number = (int)be16(layers.items[0], 0), .cents = (int)whole(be_half(layers.items[0], 20))});
        }
        return bank_cue(pack, &bank, &voices);
    }
    fail("slot 5 holds no sound key %lld", (long long)number);
}

static void apply_cues(Pack *pack, const Overlay *overlay) { cues_apply(pack, overlay, find_cue); }

static const Handler HANDLERS[] = {
    {"cues", nullptr, apply_cues},
    {"clip-patch", nullptr, clip_patch_apply},
    {"seeded", "lights.json", turok1_lights},
    {"seeded", "camera_tour.json", camera_tour_apply},
    {"seeded", "spawns.json", seeds_apply},
    {"seeded", "light_profile.json", light_level_apply},
};
static const char *const SOURCES[] = {"0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44"};

const Converter turok1_converter = {.id = "turok1", .version = "9", .ending = "rompack", .sources = SOURCES,
                                    .source_count = COUNT(SOURCES), .read = load_n64, .convert = convert, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS)};
