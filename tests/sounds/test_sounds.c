/* The export of every sound: each sound of the effect bank and of the instrument bank is a file under its number, or stands in the
 * list as empty. */
#include "core/sounds/sounds.h"
#include "test.h"

/* Offsets in the made image: the control file of each bank and the one sample file. */
enum { EFFECTS = 0, INSTRUMENTS = 0x200, SAMPLE_FILE = 0x400 };

static void put_words(Buffer *out, size_t at, const uint32_t *words, size_t count)
{
    while (out->size < at) {
        put_u8(out, 0);
    }
    for (size_t i = 0; i < count; i++) {
        put_be32(out, words[i]);
    }
}

#define WORDS(at, ...) put_words(out, (at), (const uint32_t[]){__VA_ARGS__}, COUNT(((const uint32_t[]){__VA_ARGS__})))

/* A control file has its records at fixed places: instruments at 0x40 and 0x60, sounds at 0x80 and 0x90, wave tables at 0xA0 and
 * 0xC0, the book of zeros at 0x100 and the loop at 0x140. Its pointers count from its start. */
static void put_waves(Buffer *out, size_t control)
{
    WORDS(control + 0x80, 0, 0, 0xA0);
    WORDS(control + 0x90, 0, 0, 0xC0);
    WORDS(control + 0xA0, 0, 18, 0, 0x140, 0x100); /* two frames with a loop */
    WORDS(control + 0xC0, 18, 0, 0, 0, 0x100);     /* no samples */
    WORDS(control + 0x100, 2, 1);
    WORDS(control + 0x140, 1, 32, 0xFFFFFFFF); /* its state of zeros is the first frame */
}

static Source made_banks(void)
{
    Buffer made = {0}, *out = &made;
    /* The effects: one instrument whose records stand in the reverse of their pointers. */
    WORDS(EFFECTS, 0x42310001, 0x20);
    WORDS(EFFECTS + 0x20, 0x00010000, 0, 0, 0x40);
    WORDS(EFFECTS + 0x40, 0, 0, 0, 2, 0x90, 0x80);
    put_waves(out, EFFECTS);
    /* The instruments: a drum set, an empty place and one instrument. */
    WORDS(INSTRUMENTS, 0x42310001, 0x20);
    WORDS(INSTRUMENTS + 0x20, 0x00020000, 0, 0x60, 0, 0x40);
    WORDS(INSTRUMENTS + 0x40, 0, 0, 0, 2, 0x90, 0x80);
    WORDS(INSTRUMENTS + 0x60, 0, 0, 0, 1, 0x80);
    put_waves(out, INSTRUMENTS);
    /* Two frames of scale 0 and a book of zeros: each sample is its step. */
    put_words(out, SAMPLE_FILE, nullptr, 0);
    put_zeros(out, 9);
    put(out, "\x00\x12\x34\x56\x70\x00\x00\x00\x00", 9);
    Source source = made_source();
    source.data = bytes_of(out);
    return source;
}

static Pack made_pack(const Source *source)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    sounds_export(&pack, (BankPlace){EFFECTS, 0, SAMPLE_FILE}, (BankPlace){INSTRUMENTS, 0, SAMPLE_FILE});
    return pack;
}

static unsigned sample_of(Bytes wav, size_t index) { return (unsigned)wav.data[44 + 2 * index] | (unsigned)wav.data[45 + 2 * index] << 8; }

static void every_effect_is_a_file_under_its_number_with_its_own_samples(void)
{
    Source source = made_banks();
    Pack pack = made_pack(&source);
    Bytes wav = pack_bytes(&pack, "audio/demo/sfx/0000.wav");
    CHECK(wav.size == 44 + 64);
    CHECK(!sample_of(wav, 0) && sample_of(wav, 16) == 1 && sample_of(wav, 17) == 2 && sample_of(wav, 22) == 7);
    CHECK(!pack_find(&pack, "audio/demo/sfx/0001.wav"));
    const Json *rows = json_get(pack_json(&pack, "data/demo/sounds.json"), "effects");
    CHECK(rows->count == 2 && json_get_int(rows->items[0], "number") == 0);
    CHECK(!strcmp(json_get_text(rows->items[0], "path"), "audio/demo/sfx/0000.wav"));
    CHECK(json_get_int(rows->items[0], "loop_start") == 1&& json_get_int(rows->items[0], "loop_end") == 32);
    CHECK(json_get_int(rows->items[0], "repeats") == 0xFFFFFFFF);
    CHECK(json_get_int(rows->items[1], "number") == 1 && json_find(rows->items[1], "empty") &&
          !json_find(rows->items[1], "path"));
}

static void every_sound_of_each_instrument_and_of_the_drums_is_a_file(void)
{
    Source source = made_banks();
    Pack pack = made_pack(&source);
    const Json *rows = json_get(pack_json(&pack, "data/demo/sounds.json"), "instruments");
    CHECK(rows->count == 3);
    CHECK(json_get_int(rows->items[0], "instrument") == -1 && json_get_int(rows->items[0], "number") == 0);
    /* The number of a sound of an instrument is its place in the instrument. */
    CHECK(json_get_int(rows->items[1], "instrument") == 1 && json_find(rows->items[1], "empty"));
    CHECK(json_get_int(rows->items[2], "instrument") == 1 && json_get_int(rows->items[2], "number") == 1);
    CHECK(pack_bytes(&pack, "audio/demo/instruments/drums-000.wav").size == 44 + 64);
    CHECK(pack_bytes(&pack, "audio/demo/instruments/001-001.wav").size == 44 + 64);
    CHECK(!pack_find(&pack, "audio/demo/instruments/001-000.wav"));
}

TestList sounds_tests(void)
{
    static const Test tests[] = {
        {"every_effect_is_a_file_under_its_number_with_its_own_samples", every_effect_is_a_file_under_its_number_with_its_own_samples},
        {"every_sound_of_each_instrument_and_of_the_drums_is_a_file", every_sound_of_each_instrument_and_of_the_drums_is_a_file},
    };
    return (TestList){tests, COUNT(tests)};
}
