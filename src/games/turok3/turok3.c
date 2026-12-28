/* The pack of the third game: its fighters and its arenas. */
#include "games/turok3/turok3.h"

#include "core/clip_patch.h"
#include "core/light_level.h"
#include "core/light_rig.h"
#include "core/n64music.h"
#include "core/seeds.h"
#include "games/games.h"

const Layout TUROK3 = {
    .pack = "turok3",
    .title = "Turok 3",
    .sha256 = "26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706",
    .root = 0xDD59A4,
    .slots = {{"objects", 0}, {"actors", 1}, {"pictures", 3}, {"levels", 5}},
    .planes = false,
    .colour_word = 3,
    .flag_word = 1,
};

enum { SOUND_FILE = 0xAC98D4, SAMPLES = 0x2182AC };

/* A match of the game picks a song from a list of 38, whatever its level. So an arena picks from the songs of a chapter of the story: a
 * level of the story from those of its own, and a level of a match, which belongs to none, from those of Chapter 2. */
static const struct {
    int first, last; /* the archives of the chapter */
} CHAPTERS[] = {{0, 13}, {14, 30}, {31, 40}, {41, 55}, {56, 69}};
enum { MATCH_CHAPTER = 1, FIRST_MATCH = 100 };

static SongLevels song_levels(const ArenaRow *row)
{
    size_t chapter = row->archives[0] >= FIRST_MATCH ? MATCH_CHAPTER : 0;
    while (row->archives[0] < FIRST_MATCH && row->archives[0] > CHAPTERS[chapter].last) {
        chapter++;
        NEED(chapter < COUNT(CHAPTERS), "the arena %s lies in no chapter", row->id);
    }
    return (SongLevels){row->id, CHAPTERS[chapter].first, CHAPTERS[chapter].last};
}

/* Every song of the five chapters. Songs 2 and 24 stay under the common loudness even at full gain. */
static const SongGain GAINS[] = {
    {2, 1}, {3, 0.53}, {5, 0.59}, {8, 0.34}, {9, 0.74}, {10, 0.4}, {12, 0.54}, {15, 0.44}, {17, 0.5}, {18, 0.37}, {19, 0.45},
    {20, 0.51}, {21, 0.46}, {22, 0.41}, {24, 1}, {25, 0.94}, {26, 0.5}, {28, 0.37}, {29, 0.46}, {30, 0.75}, {31, 0.61},
    {33, 0.45}, {35, 0.38}, {37, 0.47}, {39, 0.35}, {40, 0.27}, {51, 0.75}, {52, 0.4}, {53, 0.54}, {54, 0.5}, {55, 0.31},
    {56, 0.91}, {57, 0.44}};

static CueSounds find_cue(Pack *pack, int64_t number);

static void convert(Pack *pack)
{
    const Fighter *fighters = turok3_characters(pack);
    Arenas arenas = {0};
    turok3_add_arenas(pack, &arenas);
    SongLevels levels[ARENA_ROWS];
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        levels[i] = song_levels(&TUROK3_ARENAS[i]);
    }
    const Score score = {.bank = {0x1E0034, 0x800014, SAMPLES}, .start = SOUND_FILE, .songs = table_songs, .region = 0x62,
                         .levels = levels, .level_count = COUNT(levels), .gains = GAINS, .gain_count = COUNT(GAINS)};
    music_add(pack, &TUROK3, &score, &arenas);
    catalog_add(pack, "rompack", TUROK3.title, fighters, FIGHTER_COUNT, &arenas);
    turok3_weapons(pack, find_cue);
}

/* A sound number is a key of the effect tables of the sound data file. Its layers name sounds of the one instrument of the second bank,
 * and that is the table between the two numberings. */
static CueSounds find_cue(Pack *pack, int64_t number)
{
    Bank bank = bank_open_effects(pack->source, (BankPlace){0x1E8F94, 0x808F74, SAMPLES});
    Voices voices = effect_voices(pack->source, SOUND_FILE, (uint32_t)number);
    return bank_cue(pack, &bank, &voices);
}

static void apply_cues(Pack *pack, const Overlay *overlay) { cues_apply(pack, overlay, find_cue); }

static const Handler HANDLERS[] = {
    {"cues", nullptr, apply_cues},
    {"clip-patch", nullptr, clip_patch_apply},
    {"seeded", "lights.json", turok3_lights},
    {"seeded", "camera_tour.json", camera_tour_apply},
    {"seeded", "spawns.json", seeds_apply},
    {"seeded", "light_profile.json", light_level_apply},
};
static const char *const SOURCES[] = {"26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706"};

const Converter turok3_converter = {.id = "turok3", .version = "13", .ending = "rompack", .sources = SOURCES,
                                    .source_count = COUNT(SOURCES), .read = load_n64, .convert = convert, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS)};
