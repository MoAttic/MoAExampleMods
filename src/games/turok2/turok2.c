/* The pack of the second game: its fighters and, in a build with items or maps, its weapons with its pickups and its arenas. */
#include "games/turok2/turok2.h"

#include "core/audit.h"
#include "core/clip_patch.h"
#include "core/light_level.h"
#include "core/light_rig.h"
#include "core/n64music.h"
#include "core/seeds.h"
#include "core/sounds/sounds.h"
#include "games/games.h"

const Layout TUROK2 = {
    .pack = "turok2",
    .sha256 = "9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b",
    .root = 0xFCBFB4,
    .slots = {{"objects", 0}, {"actors", 1}, {"pictures", 3}, {"levels", 5}, {"warps", 8}},
    .planes = true,
    .colour_word = 3,
    .flag_word = 2,
};

/* Two closed rooms of Fish in a Barrel are all water. */
static const int FISH_RAFTS[] = {11, 6};

/* The archives 136 to 154 are all the arenas of the matches, in the order of the menu of the cartridge, which gives their titles: 13 for
 * Blood Lust and 6 for Frag Tag. An archive names itself otherwise at times, and the last five hold a number alone. The set of textures
 * is the choice of the player on the cartridge, and here each arena has one that suits it. */
static const ArenaRow ARENAS[] = {
    {"experimentata", "Experimentata", 136, 9001, SET_STEEL_MILL, "Experimentata  (1)", nullptr, 0, 0, 1},
    {"moonlit-mayhem", "Moonlit Mayhem", 137, 9002, SET_CASTLE, "Moonlit Mayhem (2)", nullptr, 0, 0, 1},
    {"close-quartered", "Close Quartered", 138, 9003, SET_JAILHOUSE, "Endangered species (3)", nullptr, 0, 0, 1},
    {"vulcans-forge", "Vulcan's Forge", 139, 9004, SET_RED_DRAGON, "Vulcan's Forge (4)", nullptr, 0, 0, 1},
    {"teleportastic", "Teleportastic", 140, 9005, SET_STEEL_MILL, "Teleportastic (5)", nullptr, 0, 1.5, 1},
    {"mirrororrim", "Mirrororrim", 141, 9006, SET_CATACOMBS, "MirrorrorriM (6)", nullptr, 0, 0, 1},
    {"fish-in-a-barrel", "Fish in a Barrel", 142, 9007, SET_OAK_FORT, "Fish in a barrel (7)", FISH_RAFTS, COUNT(FISH_RAFTS), 0, 1},
    {"h-2-whoa", "H 2 Whoa!", 143, 9008, SET_BIG_CITY, "H 2 Whoa! (8)", nullptr, 0, 0, 1},
    {"escheria", "Escheria", 144, 9009, SET_CASTLE, "Escheria (9)", nullptr, 0, 0, 1},
    {"mosh-crypt", "Mosh Crypt", 145, 9010, SET_CATACOMBS, "Mosh crypt (10)", nullptr, 0, 0, 1},
    {"squares-cubed", "Squares Cubed", 146, 9011, SET_STEEL_MILL, "Squares Cubed (11)", nullptr, 0, 0, 1},
    {"crazy-eight", "Crazy Eight", 147, 9012, SET_BIG_CITY, "Crazy Eight (12)", nullptr, 0, 0, 1},
    {"bullseye", "Bullseye", 148, 9013, SET_OAK_FORT, "Bullseye (13)", nullptr, 0, 0, 1},
    {"madhouse", "Madhouse!", 149, 9015, SET_JAILHOUSE, "Madhouse! (14)", nullptr, 0, 0, 1},
    {"snap", "Snap", 150, 9016, SET_CASTLE, "15", nullptr, 0, 0, 1},
    {"sneaks-n-ladders", "Sneaks N Ladders", 151, 9017, SET_OAK_FORT, "16", nullptr, 0, 0, 1},
    {"primattica", "Primattica", 152, 9018, SET_RED_DRAGON, "17", nullptr, 0, 0, 1},
    {"crossfire", "Crossfire", 153, 9019, SET_STEEL_MILL, "18", nullptr, 0, 0, 1},
    {"yngwtsf", "Y.N.G.W.T.S.F.", 154, 9020, SET_BIG_CITY, "19", nullptr, 0, 0, 1},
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

/* The bank of the effects and that of the instruments of the music. */
static const BankPlace EFFECTS = {0x1EAD0C, 0x48AD0C, SAMPLES}, INSTRUMENTS = {0x1E0014, 0x480014, SAMPLES};

/* The arenas of the matches name no song, so each plays that of the level of the story in LEVELS whose walls or mood are nearest. */
static const SongLevels LEVELS[] = {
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
};
/* The gain of song 6, of the Lightship, is the middle one of the others and is not measured. */
static const SongGain GAINS[] = {{1, 0.35}, {2, 0.24}, {3, 0.45}, {4, 0.27}, {5, 0.46}, {6, 0.35}};
const Score TUROK2_SCORE = {.bank = {0x1E0014, 0x480014, SAMPLES}, .start = SOUND_FILE, .region = 0x5A,
                            .levels = LEVELS, .level_count = COUNT(LEVELS), .gains = GAINS, .gain_count = COUNT(GAINS)};

static CueSounds find_cue(Pack *pack, int64_t number);

static void convert(Pack *pack)
{
    Cart cart = cart_open(pack);
    Fighters fighters = turok2_characters(pack, &cart);
    Arenas arenas = {0};
    if (MODINSTALLER_MAPS) {
        const Json *catalog = turok2_catalog(pack->source->sha256);
        for (size_t i = 0; i < COUNT(ARENAS); i++) {
            turok2_catalog_arena(catalog, ARENAS[i].archive);
            turok2_add_arena(pack, &cart, &ARENAS[i], &arenas);
        }
        music_add(pack, &TUROK2, &TUROK2_SCORE, &arenas);
        turok2_export_levels(pack, &cart, &arenas); /* behind the music, which names the arenas of the matches alone */
    }
    catalog_add(pack, "rompack", turok2_converter.title, fighters.items, fighters.count, &arenas);
    sounds_export(pack, EFFECTS, INSTRUMENTS);
    if (MODINSTALLER_ITEMS) {
        turok2_weapons(pack, find_cue);
        turok2_pickups(pack, find_cue);
    }
    shapes_export(pack, &TUROK2, &TUROK2_SHAPES);
    figures_export(pack, &TUROK2, &TUROK2_FIGURES);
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
    {"seeded", "lights.json", turok2_lights},
    {"seeded", "camera-tour.json", camera_tour_apply},
    {"seeded", "spawns.json", seeds_apply},
    {"seeded", "light-profile.json", light_level_apply},
};

static const Shift SAME[] = {{0xFCBFB4, 0xFCBFB4}, {0x1EAD0C, 0x1EAD0C}, {0x1E0014, 0x1E0014}, {SAMPLES, SAMPLES}, {SOUND_FILE, SOUND_FILE}};
static const Shift GERMAN[] = {{0xFCBFB4, 0xEA10DC}, {0x1EAD0C, 0x1EAD0C}, {0x1E0014, 0x1E0014}, {SAMPLES, 0x20E8FC}, {SOUND_FILE, 0xBA0BAC}};

/* The pictures of the reference image that an edition lacks are texts in its four languages, and it has others in their place. */
static const Run FULL_ENGLISH[] = {{0, 0, 1599}, {1600, 1601, 239}};
static const Run FIRST_ENGLISH[] = {{0, 0, 607}, {608, 608, 991}, {1600, 1601, 238}};
static const Run IN_GERMAN[] = {{0, 0, 275}, {276, 276, 618}, {895, 895, 167}, {1066, 1066, 14}, {1082, 1082, 247}, {1331, 1329, 511}};
static const Run GERMAN_OBJECTS[] = {{80, 2363, 1}, {83, 1155, 1}, {103, 1093, 1}, {107, 1166, 1}, {110, 757, 1}, {118, 1679, 1}, {323, 225, 1}};
static const Run GERMAN_ACTORS[] = {{29, 502, 10}};
static const Numbering GERMAN_MEMBERS[] = {{"objects", GERMAN_OBJECTS, COUNT(GERMAN_OBJECTS)}, {"actors", GERMAN_ACTORS, COUNT(GERMAN_ACTORS)}};
enum { PICTURES = 1842 };
/* What the fighters say as they are picked. */
static const Line GERMAN_LINES[] = {{15313, 831, 0xFA46}, {15413, 832, 0xFA46}, {15513, 833, 0xFA46}, {15613, 212, 0xFD43}, {15713, 834, 0xFA46},
                                    {15813, 107, 0xFD43}, {15913, 835, 0xFA46}, {16115, 829, 0xFD43}, {16213, 830, 0xFA46}};

static const char *const CARTS[] = {"NT2", "NTY"};
static const Edition EDITIONS[] = {
    {.sha256 = "9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b", .serial = "NUS-NT2X-EUR", .name = "Europe (En, Fr, Es, It)"},
    {.sha256 = "6c8ec2083adeb6eb7bc0aad865384f77a8f89a98ff21b74a630dd85e8256ebf8", .serial = "NUS-NT2P-EUR", .name = "Europe",
     .shifts = SAME, .shift_count = COUNT(SAME), .pictures = FULL_ENGLISH, .picture_runs = COUNT(FULL_ENGLISH), .picture_count = PICTURES},
    {.sha256 = "a182ff273697bd337c17be427041a1dee6dec0f90d7d62407843c5eabb7e6ef0", .serial = "NUS-NT2E-USA", .name = "USA", .apart = "stores the same triangles in another order, and rounds otherwise",
     .shifts = SAME, .shift_count = COUNT(SAME), .pictures = FIRST_ENGLISH, .picture_runs = COUNT(FIRST_ENGLISH), .picture_count = PICTURES},
    {.sha256 = "cb62df8e8085fc1828b943723b2cd164aeabbe53b2940314189d4133233dfb86", .serial = "NUS-NT2E-USA", .name = "USA Rev 1", .revision = 1,
     .shifts = SAME, .shift_count = COUNT(SAME), .pictures = FULL_ENGLISH, .picture_runs = COUNT(FULL_ENGLISH), .picture_count = PICTURES},
    {.sha256 = "7545e13528bad67c540668777322ed82e69d7d76efdcd46e6bf46a48a1289f5d", .serial = "NUS-NT2D-NOE", .name = "Germany", .apart = "has other cries of pain and death, stores triangles in another order and rounds otherwise",
     .shifts = GERMAN, .shift_count = COUNT(GERMAN), .pictures = IN_GERMAN, .picture_runs = COUNT(IN_GERMAN), .picture_count = PICTURES,
     .members = GERMAN_MEMBERS, .member_banks = COUNT(GERMAN_MEMBERS), .lines = GERMAN_LINES, .line_count = COUNT(GERMAN_LINES)},
    {.sha256 = "59ef6223fec824af3499ec37d08432190c648c1061aa877d0373da3e918443a1", .serial = "NUS-NTYE-USA", .name = "USA, kiosk demo",
     .refusal = "a demo, which lacks most of the game"},
    {.sha256 = "9b3cda34ff7926fd0d39ac6d97dff4736ac0ab024a4c69fa0b7ce5ad03634357", .serial = "NUS-NTYP-EUR", .name = "Europe, kiosk demo",
     .refusal = "a demo, which lacks most of the game"},
};

/* Its fighters idle armed. All pickups turn, and each has a sound as it comes back. */
static const AuditRules AUDIT = {.reach = 0.8, .elbow = 30, .story = {PICKUP_SPIN, true}, .match = {PICKUP_SPIN, true}};

const Converter turok2_converter = {.id = "turok2", .version = "1", .title = "Turok 2", .ending = "rompack", .editions = EDITIONS,
                                    .edition_count = COUNT(EDITIONS), .carts = CARTS, .cart_count = COUNT(CARTS), .read = load_n64, .convert = convert, .character = turok2_character, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS), .audit = &AUDIT};
