/* The pack of the first game: its fighters and, in a build with items, its weapons and its pickups. The game has no matches, so only a build with maps holds
 * arenas: the level archives as they are stored. */
#include "games/turok1/stored.h"

#include "core/audit.h"
#include "core/clip_patch.h"
#include "core/n64audio.h"
#include "core/number.h"
#include "core/normalization.h"
#include "core/sounds/sounds.h"
#include "games/games.h"

const Layout TUROK1 = {
    .pack = "turok1",
    .sha256 = "0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44",
    .root = 0x1F00,
    .slots = {{"objects", 0}, {"actors", 1}, {"pictures", 3}, {"sounds", 5}, {"levels", 6}, {"warps", 8}},
};

/* The bank of the effects and that of the instruments of the music. */
static const BankPlace EFFECTS = {0x667230, 0, 0x672500}, INSTRUMENTS = {0x626DD0, 0, 0x628350};

static CueSounds find_cue(Pack *pack, int64_t number);

static void convert(Pack *pack)
{
    Fighter fighters[TUROK1_FIGHTERS];
    turok1_fighters(pack, fighters);
    Arenas arenas = {0};
    if (MODINSTALLER_MAPS) {
        turok1_export_levels(pack, &arenas);
    }
    catalog_add(pack, "rompack", turok1_converter.title, fighters, TUROK1_FIGHTERS, &arenas);
    sounds_export(pack, EFFECTS, INSTRUMENTS);
    if (MODINSTALLER_ITEMS) {
        turok1_weapons(pack, find_cue);
        turok1_pickups(pack, find_cue);
    }
    shapes_export(pack, &TUROK1, &TUROK1_SHAPES);
    figures_export(pack, &TUROK1, &TUROK1_FIGURES);
}

/* The volume and the fade of a layer are not decoded. All layers count alike and all effects take the falloff of the normalization. */
static Voice layer_voice(Bytes layer, const char *falloff)
{
    return (Voice){.number = (int)be16(layer, 0), .cents = (int)whole(be_half(layer, 20)), .falloff = falloff, .gain = 1};
}

Voices turok1_voices(const BytesList *layers)
{
    Voices out = {0};
    if (!layers->count) {
        return out;
    }
    const char *falloff = normalization_falloff(normalization(), "turok1");
    Voice voice = layer_voice(layers->items[0], falloff);
    Voice *over = mem(layers->count - 1, sizeof *over);
    for (size_t k = 1; k < layers->count; k++) {
        over[k - 1] = layer_voice(layers->items[k], falloff);
    }
    voice.over = over;
    voice.over_count = layers->count - 1;
    PUSH(&out, voice);
    return out;
}

/* A sound number is a key of slot 5: a set of a key table and, for each key, a table of 32 byte layers. All layers of a key sound
 * together. No start delay of a layer is decoded, so all start at once. The random pitch of this game is not decoded, so its swing
 * is 0. */
static CueSounds find_cue(Pack *pack, int64_t number)
{
    Bank bank = bank_open_effects(pack->source, EFFECTS);
    Span at = layout_span(&TUROK1, pack->source, "sounds");
    BytesList parts = members(cut(pack->source->data, at.start, at.end));
    BytesList keys = rows(member(&parts, 0), 4), found = members(member(&parts, 1));
    NEED(keys.count == found.count, "the sound keys and their layers do not match");
    for (size_t i = keys.count; i-- > 0;) {
        if (be32(keys.items[i], 0) != number) {
            continue;
        }
        BytesList layers = rows(found.items[i], 32);
        Voices voices = turok1_voices(&layers);
        return bank_cue(pack, &bank, &voices);
    }
    fail("slot 5 holds no sound key %lld", (long long)number);
}

static void apply_cues(Pack *pack, const Overlay *overlay) { cues_apply(pack, overlay, find_cue); }

static const Handler HANDLERS[] = {
    {"cues", nullptr, apply_cues},
    {"clip-patch", nullptr, clip_patch_apply},
};

/* Every image of Europe and of the USA holds the same banks at the same places, and another program. */
static const Shift SAME[] = {{0x1F00, 0x1F00}, {0x667230, 0x667230}, {0x672500, 0x672500}, {0x626DD0, 0x626DD0}, {0x628350, 0x628350}};
/* The three images of Germany hold the banks of their own, which are the same in all of them. */
static const Shift GERMAN[] = {{0x1F00, 0x1F00}, {0x667230, 0x649650}, {0x672500, 0x654730}, {0x626DD0, 0x6091F0}, {0x628350, 0x60A770}};

static const Run IN_GERMAN[] = {{0, 0, 58}, {59, 58, 2}, {62, 60, 15}, {78, 75, 239}, {330, 316, 1}, {332, 318, 1}, {338, 320, 60}, {399, 381, 342},
                                {745, 723, 1}, {758, 725, 3}, {764, 728, 7}, {772, 736, 5}, {778, 742, 84}, {871, 826, 14}, {887, 840, 12},
                                {900, 852, 5}, {906, 858, 127}};
enum { PICTURES = 1033 };
/* The clips 22 and 47 of the Soldier, in which he dies, are not on it. */
static const Run GERMAN_SOLDIER[] = {{0, 0, 22}, {23, 22, 24}, {48, 46, 12}};
/* The hand of the Longhunter stands behind the parts of his gun. */
static const Run GERMAN_HAND[] = {{0, 0, 1}, {1, 7, 1}, {2, 1, 6}};
static const Numbering GERMAN_MEMBERS[] = {{"soldier", GERMAN_SOLDIER, COUNT(GERMAN_SOLDIER)},
                                           {"longhunter joint 18", GERMAN_HAND, COUNT(GERMAN_HAND)}};

static const char *const CARTS[] = {"NTU"};
static const Edition EDITIONS[] = {
    {.sha256 = "0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44", .serial = "NUS-NTUP-EUR", .name = "Europe Rev 1", .revision = 1},
    {.sha256 = "9c9ea5dffe062ebc5038827a5b1d16100752561de6d904eec4186620bc351a0a", .serial = "NUS-NTUP-EUR", .name = "Europe",
     .shifts = SAME, .shift_count = COUNT(SAME)},
    {.sha256 = "4c12397d7a85896e488df15f1329f7fe66502323fcec589b7e0c726a1c93c969", .serial = "NUS-NTUP-EUR", .name = "Europe Rev 2", .revision = 2,
     .shifts = SAME, .shift_count = COUNT(SAME)},
    {.sha256 = "4111045ae8e05da883037906dc9f693d8e6f55ad6b3a0c43a9472c632486e082", .serial = "NUS-NTUE-USA", .name = "USA",
     .shifts = SAME, .shift_count = COUNT(SAME)},
    {.sha256 = "876dc5e9962962b3fdf6248b7611c62b0df117a855d987b39cf8ee1fb3257f96", .serial = "NUS-NTUE-USA", .name = "USA Rev 1", .revision = 1,
     .shifts = SAME, .shift_count = COUNT(SAME)},
    {.sha256 = "3f46508afd36173886f8a6ea65066663c431be9e1edb8d299356569d87e48bab", .serial = "NUS-NTUE-USA", .name = "USA Rev 2", .revision = 2,
     .shifts = SAME, .shift_count = COUNT(SAME)},
    {.sha256 = "5bf631a7a35a44ce8f5f29e30c6882bb533a7ec09074549e21d32f8163d1ecf0", .serial = "NUS-NTUD-NOE", .name = "Germany", .apart = "has robots for the Soldier and the Longhunter, and rounds otherwise",
     .shifts = GERMAN, .shift_count = COUNT(GERMAN), .pictures = IN_GERMAN, .picture_runs = COUNT(IN_GERMAN), .picture_count = PICTURES,
     .members = GERMAN_MEMBERS, .member_banks = COUNT(GERMAN_MEMBERS)},
    {.sha256 = "516cd32e66166cce82e49c4b6bb8054a677fb482141282b1cc682bff6dce1371", .serial = "NUS-NTUD-NOE", .name = "Germany Rev 1", .apart = "has robots for the Soldier and the Longhunter, and rounds otherwise", .revision = 1,
     .shifts = GERMAN, .shift_count = COUNT(GERMAN), .pictures = IN_GERMAN, .picture_runs = COUNT(IN_GERMAN), .picture_count = PICTURES,
     .members = GERMAN_MEMBERS, .member_banks = COUNT(GERMAN_MEMBERS)},
    {.sha256 = "f608a67ab6c3262683da4d207c029ff8d2a08e5aa6375e583935c094503b10b7", .serial = "NUS-NTUD-NOE", .name = "Germany Rev 2", .apart = "has robots for the Soldier and the Longhunter, and rounds otherwise", .revision = 2,
     .shifts = GERMAN, .shift_count = COUNT(GERMAN), .pictures = IN_GERMAN, .picture_runs = COUNT(IN_GERMAN), .picture_count = PICTURES,
     .members = GERMAN_MEMBERS, .member_banks = COUNT(GERMAN_MEMBERS)},
};

/* Its fighters let their fists hang or hold a staff or a rifle across the body, so their elbows say nothing of a weapon that points ahead.
 * All pickups turn, and none has a sound as it comes back. */
static const AuditRules AUDIT = {.reach = 0.7, .story = {PICKUP_SPIN, false}, .match = {PICKUP_SPIN, false}};

const Converter turok1_converter = {.id = "turok1", .version = "1", .title = "Turok 1", .ending = "rompack", .editions = EDITIONS,
                                    .edition_count = COUNT(EDITIONS), .carts = CARTS, .cart_count = COUNT(CARTS), .read = load_n64, .convert = convert, .character = turok1_character, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS), .audit = &AUDIT};
