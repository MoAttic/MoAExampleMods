#include "core/n64audio.h"

#include <stdlib.h>

#include "core/files.h"
#include "core/number.h"

enum { FRAME = 9, SAMPLES = 16, HALF = 8, ORDER = 2 };

static int clamped(int64_t value) { return value < -32768 ? -32768 : value > 32767 ? 32767 : (int)value; }

int16_t *vadpcm(Bytes data, const int *book, size_t predictors)
{
    NEED(data.size % FRAME == 0, "%zu bytes are no VADPCM stream", data.size);
    int16_t *out = mem(data.size / FRAME * SAMPLES, sizeof *out);
    int64_t older = 0, newer = 0;
    for (size_t frame = 0; frame < data.size / FRAME; frame++) {
        const uint8_t *bytes = data.data + frame * FRAME;
        unsigned scale = bytes[0] >> 4, predictor = bytes[0] & 15;
        NEED(predictor < predictors, "a frame names predictor %u, which the book does not hold", predictor);
        const int *first = book + predictor * SAMPLES, *second = first + HALF;
        for (int part = 0; part < SAMPLES / HALF; part++) {
            int64_t steps[HALF], made[HALF];
            for (int i = 0; i < HALF; i++) {
                unsigned byte = bytes[1 + (part * HALF + i) / 2], half = i % 2 ? byte & 15 : byte >> 4;
                steps[i] = ((int64_t)half - (half > 7 ? 16 : 0)) * (1 << scale);
                int64_t sum = steps[i] * 2048 + first[i] * older + second[i] * newer;
                for (int k = 0; k < i; k++) {
                    sum += second[i - k - 1] * steps[k];
                }
                made[i] = clamped(sum >> 11);
                out[frame * SAMPLES + (size_t)(part * HALF + i)] = (int16_t)made[i];
            }
            older = made[HALF - 2];
            newer = made[HALF - 1];
        }
    }
    return out;
}

size_t bank_at(const Bank *bank, uint32_t pointer)
{
    int64_t offset = (int64_t)bank->control + pointer - (int64_t)bank->base;
    NEED(offset >= (int64_t)bank->control && offset < (int64_t)bank->data.size, "the pointer %#x leaves the control file", pointer);
    return (size_t)offset;
}

Bank bank_open(const Source *source, BankPlace place)
{
    Bank out = {.data = source->data, .control = place.control, .base = place.base, .samples = place.samples};
    NEED(be16(out.data, out.control) == 0x4231 && u8(out.data, out.control + 3) == 1, "%#zx is no bank file with one bank",
         out.control);
    out.bank = bank_at(&out, be32(out.data, out.control + 4));
    out.instruments = be16(out.data, out.bank);
    return out;
}

static int by_pointer(const void *a, const void *b)
{
    const uint32_t *x = a, *y = b;
    return (*x > *y) - (*x < *y);
}

Bank bank_open_effects(const Source *source, BankPlace place)
{
    Bank out = bank_open(source, place);
    NEED(out.instruments == 1, "%#zx is no bank file with one instrument", out.control);
    size_t instrument = bank_at(&out, be32(out.data, out.bank + 12));
    out.sound_count = be16(out.data, instrument + 14);
    NEED(out.sound_count, "%#zx holds no sound", out.control);
    out.sounds = mem(out.sound_count, sizeof *out.sounds);
    for (size_t i = 0; i < out.sound_count; i++) {
        out.sounds[i] = be32(out.data, instrument + 16 + 4 * i);
    }
    qsort(out.sounds, out.sound_count, sizeof *out.sounds, by_pointer);
    return out;
}

Sound bank_wave(const Bank *bank, size_t wave_table)
{
    Bytes data = bank->data;
    NEED(u8(data, wave_table + 8) == 0, "the wave table at %#zx is not VADPCM", wave_table);
    size_t loop = be32(data, wave_table + 12), book = bank_at(bank, be32(data, wave_table + 16));
    size_t length = be32(data, wave_table + 4);
    NEED(be32(data, book) == ORDER && be32(data, book + 4) <= 16, "the book at %#zx is not of order %d", book, ORDER);
    Sound out = {.start = be32(data, wave_table) + bank->samples, .length = length - length % FRAME, .book = book + 8,
                 .predictors = be32(data, book + 4)};
    if (loop) {
        loop = bank_at(bank, (uint32_t)loop);
        out.repeats = be32(data, loop + 8);
        out.loops = out.repeats != 0;
        out.loop_start = out.loops ? be32(data, loop) : 0;
        out.loop_end = out.loops ? be32(data, loop + 4) : 0;
        out.state = loop + 12;
    }
    NEED(out.length && out.start + out.length <= data.size &&
             (!out.loops || (out.loop_start < out.loop_end && out.loop_end <= out.length / FRAME * SAMPLES)),
         "the sound of the wave table at %#zx or its loop leaves its samples", wave_table);
    return out;
}

/* The stored state is the 16 samples before the first frame boundary after the loop start. Encoders round by one. */
static void check_loop(const Bank *bank, const Sound *sound, const int16_t *samples)
{
    size_t first = sound->loop_start / SAMPLES * SAMPLES;
    for (size_t i = 0; i < SAMPLES; i++) {
        int apart = samples[first + i] - be16s(bank->data, sound->state + 2 * i);
        NEED(apart >= -1 && apart <= 1, "the samples at %#zx do not hold the loop state of their bank", sound->start);
    }
}

Bytes bank_wav(const Bank *bank, const Sound *sound)
{
    int book[16 * SAMPLES];
    for (size_t i = 0; i < sound->predictors * SAMPLES; i++) {
        book[i] = be16s(bank->data, sound->book + 2 * i);
    }
    const int16_t *samples = vadpcm(cut(bank->data, sound->start, sound->start + sound->length), book, sound->predictors);
    if (sound->loops) {
        check_loop(bank, sound, samples);
    }
    return wav_write(samples, sound->length / FRAME * SAMPLES, SYNTH_RATE);
}

Voices effect_voices(const Source *source, size_t start, uint32_t key)
{
    Spans top = spans(source->data, start);
    Spans parts = top.count == 2 ? spans(source->data, top.items[0].start) : (Spans){0};
    NEED(parts.count == 6, "%#zx holds no effect tables", start);
    Bytes cuts[6];
    for (size_t i = 0; i < 6; i++) {
        cuts[i] = cut(source->data, parts.items[i].start, parts.items[i].end);
    }
    BytesList numbers = rows(cuts[0], 4), variants = members(cuts[2]), pitches = rows(cuts[4], 12);
    NEED(numbers.count == variants.count, "the effect numbers and variants do not match");
    Voices out = {0};
    for (size_t i = 0; i < numbers.count; i++) {
        NEED(!i || be32(numbers.items[i - 1], 0) <= be32(numbers.items[i], 0), "the effect numbers do not rise");
        if (be32(numbers.items[i], 0) != key) {
            continue;
        }
        BytesList variant = members(variants.items[i]);
        BytesList layers = rows(member(&variant, 1), 24);
        if (!layers.count) {
            continue;
        }
        Bytes layer = layers.items[0];
        int preset = be16s(layer, 10), cents = be16s(layer, 16);
        if (preset != -1) {
            NEED(preset >= 0 && (size_t)preset < pitches.count, "effect %u names no pitch preset %d", key, preset);
            cents = (int)whole(be_half(pitches.items[preset], 0));
        }
        PUSH(&out, (Voice){(int)be16(layer, 0), cents, be16s(layer, 18), be16s(layer, 20)});
    }
    return out;
}

CueSounds bank_cue(Pack *pack, const Bank *bank, const Voices *voices)
{
    CueSounds out = {0};
    for (size_t i = 0; i < voices->count; i++) {
        const Voice *voice = &voices->items[i];
        NEED(voice->number >= 0 && (size_t)voice->number < bank->sound_count, "the bank holds no sound %d", voice->number);
        size_t wave_table = bank_at(bank, be32(bank->data, bank_at(bank, bank->sounds[voice->number]) + 8));
        if (!be32(bank->data, wave_table + 4)) {
            continue;
        }
        Sound sound = bank_wave(bank, wave_table);
        const char *path = text("audio/%s/%04d.wav", pack->id, voice->number);
        if (!pack_find(pack, path)) {
            pack_add_from(pack, path, bank_wav(bank, &sound),
                          SOURCE_SPAN(pack->source, sound.start, sound.start + sound.length, {"index", voice->number}));
        }
        PUSH(&out, (CueSound){path, sound.loops, sound.loop_start, sound.loop_end, voice->cents, voice->swing_base,
                              voice->swing_reach});
    }
    return out;
}
