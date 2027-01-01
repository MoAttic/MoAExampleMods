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
static const char *const SOURCES[] = {"0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44"};

/* Its fighters let their fists hang or hold a staff or a rifle across the body, so their elbows say nothing of a weapon that points ahead.
 * All pickups turn, and none has a sound as it comes back. */
static const AuditRules AUDIT = {.reach = 0.7, .story = {PICKUP_SPIN, false}, .match = {PICKUP_SPIN, false}};

const Converter turok1_converter = {.id = "turok1", .version = "1", .title = "Turok: Dinosaur Hunter", .serial = "NUS-NTUP-EUR", .ending = "rompack", .sources = SOURCES,
                                    .source_count = COUNT(SOURCES), .read = load_n64, .convert = convert, .character = turok1_character, .handlers = HANDLERS,
                                    .handler_count = COUNT(HANDLERS), .audit = &AUDIT};
