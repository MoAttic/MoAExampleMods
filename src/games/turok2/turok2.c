/* The pack of the second game: its arenas and its fighters. */
#include "games/turok2/turok2.h"

#include "core/clip_patch.h"
#include "core/light_rig.h"
#include "core/n64music.h"
#include "core/seeds.h"
#include "games/games.h"

const Layout TUROK2 = {
    .pack = "turok2",
    .title = "Turok 2",
    .sha256 = "9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b",
    .root = 0xFCBFB4,
    .slots = {{"objects", 0}, {"pictures", 3}, {"levels", 5}},
    .planes = true,
    .colour_word = 3,
    .flag_word = 2,
};

/* Both piers of the harbour have a ramp into the water. The south one drops 2.25 m over 4.1 m. The north one drops as much over 2.05 m,
 * which is 47.7 degrees and too steep to stand on, so nobody who fell in got out there. Its foot moves out by half a metre, with the
 * harbour bed under it, which makes it 41.5 degrees. */
static const CornerMove ADIA_MOVES[] = {{138, {{0, 0, 0.5}}}, {139, {{0, 0, 0.5}}}, {175, {{0, 0, 0.5}}}, {176, {{0, 0, 0.5}}}};

static const ArenaRow ARENAS[] = {{"adia", "Port of Adia", 51, "(7) Lev1 A", ADIA_MOVES, COUNT(ADIA_MOVES)}};

const ArenaRow *arena_row(const char *id)
{
    for (size_t i = 0; i < COUNT(ARENAS); i++) {
        if (!strcmp(ARENAS[i].id, id)) {
            return &ARENAS[i];
        }
    }
    fail("no arena row has the id %s", id);
}

enum { SOUND_FILE = 0xBE1814, SAMPLES = 0x20F194 };

/* The Port of Adia is the archives 51 to 59. */
static const SongLevels LEVELS[] = {{"adia", 51, 59}};
static const SongGain GAINS[] = {{1, 0.35}};
static const Score SCORE = {.bank = {0x1E0014, 0x480014, SAMPLES}, .start = SOUND_FILE, .songs = table_songs, .region = 0x5A,
                            .levels = LEVELS, .level_count = COUNT(LEVELS), .gains = GAINS, .gain_count = COUNT(GAINS)};

static CueSounds find_cue(Pack *pack, int64_t number);

static void convert(Pack *pack)
{
    Cart cart = cart_open(pack);
    Fighters fighters = turok2_characters(pack, &cart);
    Arenas arenas = {0};
    for (size_t i = 0; i < COUNT(ARENAS); i++) {
        turok2_add_arena(pack, &cart, &ARENAS[i], &arenas);
    }
    music_add(pack, &TUROK2, &SCORE, &arenas);
    catalog_add(pack, "rompack", TUROK2.title, fighters.items, fighters.count, &arenas);
    turok2_weapons(pack, find_cue);
}

/* A sound number is a key of the effect tables of the sound data file. Its layers name sounds of the one instrument of the second bank,
 * and that is the table between the two numberings. */
static CueSounds find_cue(Pack *pack, int64_t number)
{
    Bank bank = bank_open_effects(pack->source, (BankPlace){0x1EAD0C, 0x48AD0C, SAMPLES});
    Voices voices = effect_voices(pack->source, SOUND_FILE, (uint32_t)number);
    return bank_cue(pack, &bank, &voices);
}

static void apply_cues(Pack *pack, const Overlay *overlay) { cues_apply(pack, overlay, find_cue); }

static const Handler HANDLERS[] = {
    {"cues", nullptr, apply_cues},
    {"clip-patch", nullptr, clip_patch_apply},
    {"seeded", "lights.json", turok2_lights},
    {"seeded", "camera_tour.json", camera_tour_apply},
    {"seeded", "spawns.json", seeds_apply},
};
static const char *const SOURCES[] = {"9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b"};

const Converter turok2_converter = {.id = "turok2", .version = "9", .ending = "rompack", .sources = SOURCES,
                                    .source_count = COUNT(SOURCES), .read = load_n64, .convert = convert, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS)};
