#include "core/n64audio.h"

#include <math.h>
#include <stdlib.h>

#include "core/files.h"
#include "core/number.h"

enum { FRAME = 9, SAMPLES = 16, HALF = 8, ORDER = 2, STEPS = 90 };
/* The upper two bits of the flags of a layer. The program is silent for the last one. */
static const char *const FADES[] = {"steep", "square", "plain", "silent"};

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
    Bank out = {.data = source->data, .control = source_place(source, place.control), .base = place.base,
                .samples = source_place(source, place.samples)};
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

/* The samples as the bank holds them, proved against its loop state before anything changes them. */
static const int16_t *bank_samples(const Bank *bank, const Sound *sound)
{
    int book[16 * SAMPLES];
    for (size_t i = 0; i < sound->predictors * SAMPLES; i++) {
        book[i] = be16s(bank->data, sound->book + 2 * i);
    }
    const int16_t *samples = vadpcm(cut(bank->data, sound->start, sound->start + sound->length), book, sound->predictors);
    if (sound->loops) {
        check_loop(bank, sound, samples);
    }
    return samples;
}

Bytes bank_wav(const Bank *bank, const Sound *sound)
{
    return wav_write(bank_samples(bank, sound), sound->length / FRAME * SAMPLES, SYNTH_RATE);
}

double volume_gain(double step)
{
    double from = trunc(fabs(step));
    NEED(from <= STEPS, "the volume step %g is past the table", step);
    double share = (STEPS - from) / STEPS, out = 1;
    for (int i = 0; i < 10; i++) {
        out *= share;
    }
    return out;
}

/* A layer in the 24 bytes that the programs of the later two games read: the sound, a delay, a rank and a chance, then the flags at 6,
 * the volume preset at 8, the pitch preset at 10, a pan preset at 12, the volume step at 15, and the pitch with its swing from 16 on.
 * The delay, the chance and the ramp of a volume preset are not kept. */
static Voice layer_voice(Bytes layer, const BytesList *volumes, const BytesList *pitches, uint32_t key)
{
    int preset = be16s(layer, 10), cents = be16s(layer, 16);
    if (preset != -1) {
        NEED(preset >= 0 && (size_t)preset < pitches->count, "effect %u names no pitch preset %d", key, preset);
        cents = (int)whole(be_half(pitches->items[preset], 0));
    }
    int loud = be16s(layer, 8);
    NEED(loud >= -1 && (loud < 0 || (size_t)loud < volumes->count), "effect %u names no volume preset %d", key, loud);
    double step = loud < 0 ? (int8_t)u8(layer, 15) : be_half(volumes->items[loud], 0);
    return (Voice){.number = (int)be16(layer, 0), .cents = cents, .swing_base = be16s(layer, 18), .swing_reach = be16s(layer, 20),
                   .falloff = FADES[be16(layer, 6) >> 14], .gain = volume_gain(step)};
}

Voices effect_voices(const Source *source, size_t start, uint32_t key)
{
    start = source_place(source, start);
    Spans top = spans(source->data, start);
    Spans parts = top.count == 2 ? spans(source->data, top.items[0].start) : (Spans){0};
    NEED(parts.count == 6, "%#zx holds no effect tables", start);
    Bytes cuts[6];
    for (size_t i = 0; i < 6; i++) {
        cuts[i] = cut(source->data, parts.items[i].start, parts.items[i].end);
    }
    BytesList numbers = rows(cuts[0], 4), variants = members(cuts[2]), volumes = rows(cuts[3], 12), pitches = rows(cuts[4], 12);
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
        Voice voice = layer_voice(layers.items[0], &volumes, &pitches, key);
        Voice *over = mem(layers.count - 1, sizeof *over);
        for (size_t k = 1; k < layers.count; k++) {
            over[k - 1] = layer_voice(layers.items[k], &volumes, &pitches, key);
        }
        voice.over = over;
        voice.over_count = layers.count - 1;
        PUSH(&out, voice);
    }
    for (size_t i = 0; source->edition && i < source->edition->line_count; i++) {
        const Line *line = &source->edition->lines[i];
        if (line->key == key) {
            /* The row that every line of a fighter has: full volume, no delay and no layer over it. */
            uint8_t row[] = {0, 0, 0, 0, 0x50, 0x64, 0x46, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02, 0xFA, 0, 0, 0, 0, 0, 0, 0x42, 0};
            row[0] = (uint8_t)(line->number >> 8);
            row[1] = (uint8_t)line->number;
            row[16] = (uint8_t)(line->pitch >> 8);
            row[17] = (uint8_t)line->pitch;
            PUSH(&out, layer_voice((Bytes){row, sizeof row}, &volumes, &pitches, key));
        }
    }
    return out;
}

/* A layer of a voice that has samples. */
typedef struct {
    const Voice *voice;
    Sound sound;
    const int16_t *samples;
    size_t count;
} Layer;

typedef struct {
    Layer *items;
    size_t count, room;
} Layers;

static Layers layers_of(const Bank *bank, const Voice *voice)
{
    Layers out = {0};
    for (size_t i = 0; i <= voice->over_count; i++) {
        const Voice *part = i ? &voice->over[i - 1] : voice;
        NEED(part->number >= 0 && (size_t)part->number < bank->sound_count, "the bank holds no sound %d", part->number);
        size_t wave_table = bank_at(bank, be32(bank->data, bank_at(bank, bank->sounds[part->number]) + 8));
        if (!be32(bank->data, wave_table + 4) || part->gain <= 0) {
            continue;
        }
        Sound sound = bank_wave(bank, wave_table);
        PUSH(&out, (Layer){part, sound, bank_samples(bank, &sound), sound.length / FRAME * SAMPLES});
    }
    return out;
}

/* Adds a layer to the mix at a gain. It is read at ratio samples for each one of the mix, on the line between two samples. */
static void mix_in(double *mix, size_t count, const Layer *layer, double ratio, double gain, bool repeats)
{
    double start = layer->sound.loop_start, end = layer->sound.loop_end;
    for (size_t i = 0; i < count; i++) {
        double at = (double)i * ratio;
        if (repeats && at >= end) {
            at = start + fmod(at - start, end - start);
        }
        size_t low = (size_t)at;
        if (low >= layer->count) {
            break;
        }
        double here = layer->samples[low], next = low + 1 < layer->count ? layer->samples[low + 1] : here;
        mix[i] += gain * (here + (next - here) * (at - (double)low));
    }
}

CueSounds bank_cue(const Pack *pack, const Bank *bank, const Voices *voices)
{
    CueSounds out = {0};
    for (size_t i = 0; i < voices->count; i++) {
        Layers layers = layers_of(bank, &voices->items[i]);
        if (!layers.count) {
            continue;
        }
        const Layer *first = &layers.items[0];
        const Voice *voice = first->voice;
        const char *name = text("%04d", voice->number);
        Json *sources = json_list();
        double *ratios = mem(layers.count, sizeof *ratios);
        size_t count = first->count;
        for (size_t k = 0; k < layers.count; k++) {
            const Layer *layer = &layers.items[k];
            int apart = layer->voice->cents - voice->cents;
            ratios[k] = pow(2, apart / 1200.0);
            size_t lasts = (size_t)ceil((double)layer->count / ratios[k]);
            count = !first->sound.loops && lasts > count ? lasts : count;
            name = k ? text("%s_%04d.%d", name, layer->voice->number, apart) : name;
            json_push(sources, SOURCE_SPAN(pack->source, layer->sound.start, layer->sound.start + layer->sound.length,
                                           {"index", layer->voice->number}));
        }
        double *mix = mem(count, sizeof *mix);
        for (size_t k = 0; k < layers.count; k++) {
            mix_in(mix, count, &layers.items[k], ratios[k], layers.items[k].voice->gain / voice->gain,
                   k && first->sound.loops && layers.items[k].sound.loops);
        }
        PUSH(&out, (CueSound){.name = name, .samples = mix, .count = count, .rate = SYNTH_RATE, .sources = sources,
                              .falloff = voice->falloff, .loops = first->sound.loops,
                              .loop_start = first->sound.loop_start, .loop_end = first->sound.loop_end,
                              .cents = voice->cents, .swing_base = voice->swing_base, .swing_reach = voice->swing_reach});
    }
    return out;
}
