/* The pack of the second game: its arenas and its fighters. */
#include "games/turok2/turok2.h"

#include "core/clip_patch.h"
#include "core/light_level.h"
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

/* The shafts under the two stairs of the piers. Who swims there leaves it with a dive under the pier, which no bot does. */
static const Cover ADIA_COVERS[] = {{{110, 111, 59, 60}}, {{129, 127, 126, 135}}};

/* The tower in the pit of H 2 Whoa! and Sneaks N Ladders and the two nooks of Escheria and Primattica lie nine metres and more over the next
 * floor. In H 2 Whoa! the pit itself has no way up but the flooded shafts, and two closed rooms of Fish in a Barrel are all water. */
static const Extra FISH_EXTRAS[] = {{11, 0, 0}, {6, 0, 0}};
static const Extra WHOA_EXTRAS[] = {{3, 2, 0}, {3, 2, 2}, {2, 1, 1}, {4, 1, 3}, {7, 1, 1}, {13, 1, 3}};
static const Extra SNEAKS_EXTRAS[] = {{2, 2, 0}, {4, 1, 2}, {5, 1, 1}, {14, 1, 3}};
static const Extra ESCHERIA_EXTRAS[] = {{3, 1, 2}, {5, 1, 0}}, PRIMATTICA_EXTRAS[] = {{3, 1, 0}, {4, 1, 2}};

/* The archives 136 to 154 are all the arenas of the matches, in the order of the menu of the cartridge, which gives their titles: 13 for
 * Blood Lust and 6 for Frag Tag. An archive names itself otherwise at times, and the last five hold a number alone. The set of textures
 * is the choice of the player on the cartridge, and here each arena has one that suits it. */
static const ArenaRow ARENAS[] = {
    {"adia", "Port of Adia", 51, 0, SET_CASTLE, "(7) Lev1 A", ADIA_MOVES, COUNT(ADIA_MOVES), nullptr, 0, ADIA_COVERS, COUNT(ADIA_COVERS), 0, 1, nullptr},
    {"experimentata", "Experimentata", 136, 9001, SET_STEEL_MILL, "Experimentata  (1)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"moonlit-mayhem", "Moonlit Mayhem", 137, 9002, SET_CASTLE, "Moonlit Mayhem (2)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"close-quartered", "Close Quartered", 138, 9003, SET_JAILHOUSE, "Endangered species (3)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"vulcans-forge", "Vulcan's Forge", 139, 9004, SET_RED_DRAGON, "Vulcan's Forge (4)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"teleportastic", "Teleportastic", 140, 9005, SET_STEEL_MILL, "Teleportastic (5)", nullptr, 0, nullptr, 0, nullptr, 0, 1.5, 1, nullptr},
    {"mirrororrim", "Mirrororrim", 141, 9006, SET_CATACOMBS, "MirrorrorriM (6)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"fish-in-a-barrel", "Fish in a Barrel", 142, 9007, SET_OAK_FORT, "Fish in a barrel (7)", nullptr, 0,
     FISH_EXTRAS, COUNT(FISH_EXTRAS), nullptr, 0, 0, 1, nullptr},
    {"h-2-whoa", "H 2 Whoa!", 143, 9008, SET_BIG_CITY, "H 2 Whoa! (8)", nullptr, 0, WHOA_EXTRAS, COUNT(WHOA_EXTRAS), nullptr, 0, 0, 1, nullptr},
    {"escheria", "Escheria", 144, 9009, SET_CASTLE, "Escheria (9)", nullptr, 0, ESCHERIA_EXTRAS, COUNT(ESCHERIA_EXTRAS), nullptr, 0, 0, 1, nullptr},
    {"mosh-crypt", "Mosh Crypt", 145, 9010, SET_CATACOMBS, "Mosh crypt (10)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"squares-cubed", "Squares Cubed", 146, 9011, SET_STEEL_MILL, "Squares Cubed (11)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"crazy-eight", "Crazy Eight", 147, 9012, SET_BIG_CITY, "Crazy Eight (12)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"bullseye", "Bullseye", 148, 9013, SET_OAK_FORT, "Bullseye (13)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"madhouse", "Madhouse!", 149, 9015, SET_JAILHOUSE, "Madhouse! (14)", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"snap", "Snap", 150, 9016, SET_CASTLE, "15", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"sneaks-n-ladders", "Sneaks N Ladders", 151, 9017, SET_OAK_FORT, "16", nullptr, 0, SNEAKS_EXTRAS, COUNT(SNEAKS_EXTRAS), nullptr, 0, 0, 1, nullptr},
    {"primattica", "Primattica", 152, 9018, SET_RED_DRAGON, "17", nullptr, 0, PRIMATTICA_EXTRAS, COUNT(PRIMATTICA_EXTRAS), nullptr, 0, 0, 1, nullptr},
    {"crossfire", "Crossfire", 153, 9019, SET_STEEL_MILL, "18", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"yngwtsf", "Y.N.G.W.T.S.F.", 154, 9020, SET_BIG_CITY, "19", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"marsh-g", "Death Marshes G", 67, 0, SET_CASTLE, "(23) Lev3 G", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"marsh-h", "Death Marshes H", 68, 0, SET_CASTLE, "(24) Lev3 H", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
    {"marsh-b", "Death Marshes B", 62, 0, SET_CASTLE, "(18) Lev3 B", nullptr, 0, nullptr, 0, nullptr, 0, 0, 1, nullptr},
};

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

/* The Port of Adia is the archives 51 to 59. The arenas of the matches name no song, so each plays that of the level in LEVELS whose
 * walls or mood are nearest. */
static const SongLevels LEVELS[] = {
    {"adia", 51, 59},
    {"experimentata", 98, 108},
    {"moonlit-mayhem", 125, 135},
    {"close-quartered", 51, 59},
    {"vulcans-forge", 84, 92},
    {"teleportastic", 98, 108},
    {"mirrororrim", 125, 135},
    {"fish-in-a-barrel", 61, 71},
    {"h-2-whoa", 51, 59},
    {"escheria", 125, 135},
    {"mosh-crypt", 84, 92},
    {"squares-cubed", 51, 59},
    {"crazy-eight", 98, 108},
    {"bullseye", 61, 71},
    {"madhouse", 125, 135},
    {"snap", 98, 108},
    {"sneaks-n-ladders", 61, 71},
    {"primattica", 98, 108},
    {"crossfire", 51, 59},
    {"yngwtsf", 84, 92},
    {"marsh-g", 61, 71},
    {"marsh-h", 61, 71},
    {"marsh-b", 61, 71},
};
/* The gain of song 6, of the Lightship, is the middle one of the others and is not measured. */
static const SongGain GAINS[] = {{1, 0.35}, {2, 0.24}, {3, 0.45}, {4, 0.27}, {5, 0.46}, {6, 0.35}};
const Score TUROK2_SCORE = {.bank = {0x1E0014, 0x480014, SAMPLES}, .start = SOUND_FILE, .songs = table_songs, .region = 0x5A,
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
    music_add(pack, &TUROK2, &TUROK2_SCORE, &arenas);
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
    {"seeded", "light_profile.json", light_level_apply},
};
static const char *const SOURCES[] = {"9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b"};

const Converter turok2_converter = {.id = "turok2", .version = "10", .ending = "rompack", .sources = SOURCES,
                                    .source_count = COUNT(SOURCES), .read = load_n64, .convert = convert, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS)};
