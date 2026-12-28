/* The pack of the first game: the arenas of arenas/ and the fighters. */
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

/* The compiler counts the rows of arenas/. */
#define CUT(...) {__VA_ARGS__}
#define WHOLE {0}
#define ARENA(id, title, archive, cut, island) {id, title, archive, cut, island},
const TurokArena TUROK1_ARENAS[] = {
#include "games/turok1/arenas/rows.h"
};
#undef ARENA
const size_t TUROK1_ARENA_COUNT = COUNT(TUROK1_ARENAS);
#define ARENA(id, title, archive, cut, island) {id, archive, archive},
static const SongLevels LEVELS[] = {
#include "games/turok1/arenas/rows.h"
};
#undef ARENA
static_assert(COUNT(LEVELS) == COUNT(TUROK1_ARENAS));
/* Each song was mixed from the instruments of the pack and set to the level of song 0. */
static const SongGain GAINS[] = {{0, 0.87}, {1, 0.82}, {3, 0.45}, {4, 0.58}, {5, 0.42},
                                 {7, 0.61}, {8, 0.54}, {9, 0.34}, {13, 0.49}, {14, 0.63}};
const Score TUROK1_SCORE = {.bank = {0x626DD0, 0, 0x628350}, .start = 0x1F00, .songs = read_songs, .region = 0x44,
                            .levels = LEVELS, .level_count = COUNT(LEVELS), .gains = GAINS, .gain_count = COUNT(GAINS)};

static Json *metres(Vec at)
{
    double out[3];
    for (int k = 0; k < 3; k++) {
        out[k] = rounded(at.v[k] * TUROK1_METRES, 4);
    }
    return json_floats(out, 3);
}

/* Starts are warps. Lists keep source order, so an overlay names a source placement by list and number. A level has lifts and points of
 * killing ground only when it holds some. */
static Json *level_document(const char *base, const TurokArena *arena, const Ground *ground, const Json *lifts, const Level *level,
                            const Warps *warps)
{
    Json *starts = json_list(), *instances = json_list(), *pickups = json_list();
    for (size_t i = 0; i < warps->count; i++) {
        const Warp *warp = &warps->items[i];
        if (box_holds(&arena->cut, warp->at)) {
            json_push(starts, JSON_NEW({"source", json_int(warp->source)}, {"position", metres(warp->at)},
                                       {"yaw", json_float(rounded(warp->yaw, 5))}));
        }
    }
    for (size_t i = 0; i < level->instances.count; i++) {
        const Thing *thing = &level->instances.items[i];
        const double *scale = thing->scale.v;
        if (box_holds(&arena->cut, thing->at)) {
            Json *size = json_floats((double[]){rounded(scale[0], 5), rounded(scale[1], 5), rounded(scale[2], 5)}, 3);
            json_push(instances, JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)},
                                          {"position", metres(thing->at)}, {"scale", size}));
        }
    }
    for (size_t i = 0; i < level->pickups.count; i++) {
        const Thing *thing = &level->pickups.items[i];
        if (box_holds(&arena->cut, thing->at)) {
            json_push(pickups, JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)},
                                        {"position", metres(thing->at)},
                                        {"radius", json_float(rounded(thing->radius * TUROK1_METRES, 4))}));
        }
    }
    Json *out = JSON_NEW({"schema", json_text("motech.level/1")}, {"name", json_text(arena->id)},
                         {"geometry", json_text(text("%s/level.glb", base))}, {"collision", json_text(text("%s/collision.bin", base))},
                         {"surfaces", ground->surfaces}, {"starts", starts}, {"instances", instances}, {"pickups", pickups});
    if (lifts->count) {
        json_set(out, "lifts", (Json *)lifts);
    }
    json_set(out, "ladders", ground->ladders);
    if (ground->pits->count) {
        json_set(out, "nav", JSON_NEW({"points", ground->pits}, {"links", json_list()}));
    }
    return out;
}

static Arena add_arena(Pack *pack, Library *library, const Level *level, const Warps *warps, const TurokArena *arena)
{
    const char *base = text("levels/%s/%s", pack->id, arena->id);
    Level cut = level_cut(level, &arena->cut);
    Placements drawn = level_scenery(library, level, &arena->cut);
    Triangles solid = level_close(library, level, &cut, &arena->cut, &drawn);
    Vec home = {0};
    if (arena->island >= 0) {
        NEED((size_t)arena->island < level->pickups.count, "%s: there is no pickup %d", arena->id, arena->island);
        NEED(box_holds(&arena->cut, level->pickups.items[arena->island].at), "%s: the pickup %d lies outside of the cut", arena->id,
             arena->island);
        home = vec_scaled(level->pickups.items[arena->island].at, TUROK1_METRES);
    }
    const Vec *place = arena->island >= 0 ? &home : nullptr;
    Machines machines = {.pack = pack, .library = library, .base = base, .drawn = &drawn, .solid = &solid, .home = place,
                         .lifts = json_list()};
    level_machines(&machines, &cut, &arena->cut);
    Ints objects = {0};
    Json *sources = json_list(), *own = json_list(), *ground_source = json_list();
    Bytes model = level_model(library, &drawn, &objects);
    json_push(sources, level->source);
    json_push(sources, level->actor_source);
    ints_unique(&objects);
    for (size_t i = 0; i < objects.count; i++) {
        json_push(sources, library_source(library, objects.items[i]));
    }
    pack_add(pack, text("%s/level.glb", base), model, sources);
    json_push(ground_source, level->source);
    Ground ground;
    Bytes collision = level_collision(&cut, &solid, place, &ground);
    pack_add(pack, text("%s/collision.bin", base), collision, solid.count ? sources : ground_source);
    json_push(own, level->source);
    json_push(own, warps->source);
    const char *path = text("%s/level.json", base);
    pack_add(pack, path, json_write(level_document(base, arena, &ground, machines.lifts, level, warps), false), own);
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

void turok1_check_kill(const Json *level, const Json *seeds, const Json *bounds, const char *file)
{
    enum { MOST = 32 };
    const Json *nav = json_find(level, "nav"), *kill = json_get(seeds, "kill");
    double low[3], high[3], at[3];
    NEED(kill->count <= MOST, "%s: the game holds %d kill boxes and not %zu", file, MOST, kill->count);
    json_numbers(json_get(bounds, "low"), low, 3);
    json_numbers(json_get(bounds, "high"), high, 3);
    for (size_t i = 0; nav && i < json_get(nav, "points")->count; i++) {
        json_numbers(json_get(nav, "points")->items[i], at, 3);
        bool named = at[0] < low[0] || at[0] > high[0] || at[2] < low[2] || at[2] > high[2];
        for (size_t k = 0; k < kill->count; k++) {
            const Json *seed = kill->items[k];
            named = named || (!strcmp(json_get_text(seed, "list"), "nav") && json_get_int(seed, "number") == (int64_t)i &&
                              !json_find(seed, "move"));
        }
        NEED(named, "%s: kill does not name the point %zu of nav, where the ground kills", file, i);
    }
}

static void apply_seeds(Pack *pack, const Overlay *overlay)
{
    seeds_apply(pack, overlay);
    turok1_check_kill(pack_json(pack, overlay->base), seeds_read(overlay->data), json_get(pack_json(pack, overlay->to), "bounds"),
                      overlay->file);
}

static const Handler HANDLERS[] = {
    {"cues", nullptr, apply_cues},
    {"clip-patch", nullptr, clip_patch_apply},
    {"seeded", "lights.json", turok1_lights},
    {"seeded", "camera_tour.json", camera_tour_apply},
    {"seeded", "spawns.json", apply_seeds},
    {"seeded", "light_profile.json", light_level_apply},
};
static const char *const SOURCES[] = {"0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44"};

const Converter turok1_converter = {.id = "turok1", .version = "10", .ending = "rompack", .sources = SOURCES,
                                    .source_count = COUNT(SOURCES), .read = load_n64, .convert = convert, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS)};
