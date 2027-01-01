/* The pack of the third game: its fighters and, in a build with items or maps, its weapons with its pickups and its arenas. */
#include "games/turok3/turok3.h"

#include "core/audit.h"
#include "core/clip_patch.h"
#include "core/light_level.h"
#include "core/light_rig.h"
#include "core/n64music.h"
#include "core/seeds.h"
#include "core/sounds/sounds.h"
#include "games/games.h"

const Layout TUROK3 = {
    .pack = "turok3",
    .sha256 = "26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706",
    .root = 0xDD59A4,
    .slots = {{"objects", 0}, {"actors", 1}, {"models", 2}, {"pictures", 3}, {"levels", 5}, {"warps", 8}},
    .planes = false,
    .colour_word = 3,
    .flag_word = 1,
};

enum { SOUND_FILE = 0xAC98D4, SAMPLES = 0x2182AC };

/* The bank of the effects and that of the instruments of the music. */
static const BankPlace EFFECTS = {0x1E8F94, 0x808F74, SAMPLES}, INSTRUMENTS = {0x1E0034, 0x800014, SAMPLES};

/* A match of the game picks a song from a list of 38, whatever its level. So an arena picks from the songs of Chapter 2 of the story, the
 * archives 14 to 30. */
enum { CHAPTER_FIRST = 14, CHAPTER_LAST = 30 };

static const SongGain GAINS[] = {{17, 0.5}, {18, 0.37}, {19, 0.45}, {20, 0.51}, {21, 0.46}, {22, 0.41}};

static CueSounds find_cue(Pack *pack, int64_t number);

static void convert(Pack *pack)
{
    const Fighter *fighters = turok3_characters(pack);
    Arenas arenas = {0};
    if (MODINSTALLER_MAPS) {
        turok3_add_arenas(pack, &arenas);
        SongLevels levels[ARENA_ROWS];
        for (size_t i = 0; i < ARENA_ROWS; i++) {
            levels[i] = (SongLevels){TUROK3_ARENAS[i].id, CHAPTER_FIRST, CHAPTER_LAST};
        }
        const Score score = {.bank = INSTRUMENTS, .start = SOUND_FILE, .region = 0x62,
                             .levels = levels, .level_count = COUNT(levels), .gains = GAINS, .gain_count = COUNT(GAINS)};
        music_add(pack, &TUROK3, &score, &arenas);
        turok3_export_levels(pack, &arenas); /* behind the music, which names the arenas of the matches alone */
    }
    catalog_add(pack, "rompack", turok3_converter.title, fighters, FIGHTER_COUNT, &arenas);
    sounds_export(pack, EFFECTS, INSTRUMENTS);
    if (MODINSTALLER_ITEMS) {
        turok3_weapons(pack, find_cue);
        turok3_pickups(pack, find_cue);
    }
    shapes_export(pack, &TUROK3, &TUROK3_SHAPES);
    figures_export(pack, &TUROK3, &TUROK3_FIGURES);
}

/* A sound number is a key of the effect tables of the sound data file. Its layers name sounds of the one instrument of the second bank,
 * and that is the table between the two numberings. */
static CueSounds find_cue(Pack *pack, int64_t number)
{
    Bank bank = bank_open_effects(pack->source, EFFECTS);
    Voices voices = effect_voices(pack->source, SOUND_FILE, (uint32_t)number);
    return bank_cue(pack, &bank, &voices);
}

static void apply_cues(Pack *pack, const Overlay *overlay) { cues_apply(pack, overlay, find_cue); }

static const Handler HANDLERS[] = {
    {"cues", nullptr, apply_cues},
    {"clip-patch", nullptr, clip_patch_apply},
    {"seeded", "lights.json", turok3_lights},
    {"seeded", "camera-tour.json", camera_tour_apply},
    {"seeded", "spawns.json", seeds_apply},
    {"seeded", "light-profile.json", light_level_apply},
};

static const Shift AMERICAN[] = {{0xDD59A4, 0xDD5934}, {0x1E8F94, 0x1E8F94}, {0x1E0034, 0x1E0034}, {SAMPLES, SAMPLES}, {SOUND_FILE, SOUND_FILE},
                                {TUROK3_PLAYERS, 0x100140}};

/* The clip 10 of the Raptor. */
static const Mend AMERICAN_MENDS[] = {{2, {2, 10, 5, 1}, 4, 0x28C, 0x10}, {2, {2, 10, 5, 1}, 4, 0x300, 0x600}};

static const char *const CARTS[] = {"NTK"};
static const Edition EDITIONS[] = {
    {.sha256 = "26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706", .serial = "NUS-NTKP-EUR", .name = "Europe"},
    {.sha256 = "9ac5a8049d6c0dce16fd0ac2898fb42fec42455ca8497d3244de215df1e6e096", .serial = "NUS-NTKE-USA", .name = "USA",
     .shifts = AMERICAN, .shift_count = COUNT(AMERICAN), .mends = AMERICAN_MENDS, .mend_count = COUNT(AMERICAN_MENDS)},
    {.sha256 = "c7ca62ac76c1e96181094c9b34f4991d2d927c2043013c0a9064b615f4514cd8", .serial = "NUS-NTKP-EUR", .name = "Europe, beta of 2000-05-31",
     .refusal = "a beta, whose fighters are not finished"},
    {.sha256 = "6b56c8c5a2e9c8ee4a2333acdc71f1ddaeb8c2636a660b386257ab951e60fff4", .serial = "NUS-NTKP-EUR", .name = "Europe, beta of 2000-06-06",
     .refusal = "a beta, whose fighters are not finished"},
    {.sha256 = "49be8c172cfcbc4045efac35a4c9b423788e1721360a138af76c7d5e8ddaad8a", .serial = "NUS-NTKP-EUR", .name = "Europe, beta of 2000-07-10",
     .refusal = "a beta, whose fighters are not finished"},
};

/* Its fighters idle armed. In the story the life force alone turns. A match turns all but the flags and gives them a sound as they come back. */
static const AuditRules AUDIT = {.reach = 0.8, .elbow = 30, .story = {0, false}, .match = {PICKUP_SPIN, true}, .turning = "life_force"};

const Converter turok3_converter = {.id = "turok3", .version = "1", .title = "Turok 3", .ending = "rompack", .editions = EDITIONS,
                                    .edition_count = COUNT(EDITIONS), .carts = CARTS, .cart_count = COUNT(CARTS), .read = load_n64, .convert = convert, .character = turok3_character, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS), .audit = &AUDIT};
