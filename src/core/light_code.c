#include "core/light_code.h"

#include <stdlib.h>

enum {
    HALF = 32768,
    FAR = 2047,      /* the largest leaning */
    RUN = 14,        /* a size up to here is that many ones */
    SPEED = 6,       /* how fast the trust in a view changes */
    TRUST_MOST = 1 << 24,
    WEIGHT_MOST = 1 << 20,
    ZERO = 0,        /* the places of the bits of a number */
    BELOW = 1,
    ONES = 2,
    WIDTHS = ONES + RUN,
    RESTS = 26,
    CLOSING = 5,     /* the bytes that empty the coder */
};

/* --- the stream --- */

static void shift(Coder *coder)
{
    if (coder->low < 0xFF000000U || coder->low >> 32U) {
        unsigned carry = (unsigned)(coder->low >> 32U);
        for (; coder->held; coder->held--) {
            put_u8(&coder->out, (coder->cache + carry) & 0xFFU);
            coder->cache = 0xFF;
        }
        coder->cache = (uint8_t)(coder->low >> 24U);
    }
    coder->held++;
    coder->low = (coder->low & 0x00FFFFFFU) << 8U;
}

Bytes coder_close(Coder *coder)
{
    for (int i = 0; i < CLOSING; i++) {
        shift(coder);
    }
    return bytes_of(&coder->out);
}

/* chance is that of a set bit, from 1 to CODE_CHANCES - 1. */
static void put_bit(Coder *coder, int chance, bool value)
{
    uint32_t bound = (coder->range >> 12U) * (uint32_t)chance;
    if (value) {
        coder->range = bound;
    } else {
        coder->low += bound;
        coder->range -= bound;
    }
    while (coder->range < 1U << 24U) {
        coder->range <<= 8U;
        shift(coder);
    }
}

/* --- the views --- */

/* The chance of a leaning: 4096 / (1 + e^(-leaning / 256)). */
static int chance_of(int leaning)
{
    static const int marks[33] = {1,    2,    3,    6,    10,   16,   27,   45,   73,   120,  194,  310,  488,  747,  1101, 1546, 2047,
                                  2549, 2994, 3348, 3607, 3785, 3901, 3975, 4022, 4050, 4068, 4079, 4085, 4089, 4092, 4093, 4094};
    if (leaning > FAR || leaning < -FAR) {
        return leaning > 0 ? CODE_CHANCES - 1 : 1;
    }
    int at = leaning + FAR + 1, part = at % 128;
    return (marks[at / 128] * (128 - part) + marks[at / 128 + 1] * part + 64) / 128;
}

/* The leaning of a chance, by looking for it. */
static int leaning_of(int chance)
{
    int low = -FAR, high = FAR;
    while (low < high) {
        int middle = low + (high - low) / 2;
        if (chance_of(middle) >= chance) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    return low;
}

Coder coder_open(void)
{
    Coder out = {.range = UINT32_MAX, .held = 1};
    for (int i = 0; i < CODE_CHANCES; i++) {
        out.leanings[i] = (int16_t)leaning_of(i);
    }
    return out;
}

CodeModel code_model(const int *sizes, size_t views, size_t mixes, int most)
{
    CodeModel out = {.sizes = sizes, .views = views, .most = most, .trust = mem(mixes, sizeof *out.trust)};
    for (size_t v = 0; v < views; v++) {
        size_t count = (size_t)sizes[v] * CODE_PLACES;
        out.bits[v] = mem(count, sizeof *out.bits[v]);
        for (size_t i = 0; i < count; i++) {
            out.bits[v][i].set = HALF;
        }
    }
    for (size_t i = 0; i < mixes * CODE_PLACES * views; i++) {
        out.trust[i / views / CODE_PLACES][i / views % CODE_PLACES][i % views] = 2 * 65536 / (int)(views + 2);
    }
    return out;
}

static int within(int64_t value, int most) { return value > most ? most : value < -most ? -most : (int)value; }

void code_bit(Coder *coder, CodeModel *model, const int *cases, int mix, int place, bool value)
{
    CodeBit *bits[CODE_VIEWS];
    int leaning[CODE_VIEWS];
    int32_t *trust = model->trust[mix][place];
    int64_t sum = 0;
    for (size_t v = 0; v < model->views; v++) {
        NEED(cases[v] >= 0 && cases[v] < model->sizes[v], "view %zu of the light has no case %d", v, cases[v]);
        bits[v] = &model->bits[v][cases[v] * CODE_PLACES + place];
        leaning[v] = coder->leanings[bits[v]->set / 16];
        sum += (int64_t)leaning[v] * trust[v];
    }
    int chance = chance_of(within(sum / 65536, FAR + 1));
    put_bit(coder, chance, value);
    int miss = ((value ? CODE_CHANCES : 0) - chance) * SPEED;
    for (size_t v = 0; v < model->views; v++) {
        trust[v] = within(trust[v] + (int64_t)leaning[v] * miss / 16384, TRUST_MOST);
        bits[v]->set = (uint16_t)(bits[v]->set + ((value ? 65535 : 0) - bits[v]->set) / (bits[v]->seen + 2));
        bits[v]->seen += bits[v]->seen < model->most;
    }
}

/* Whether there is any, which side, up to RUN ones for its size, and the rest as its count of bits and those. */
void code_number(Coder *coder, CodeModel *model, const int *cases, int mix, int value)
{
    code_bit(coder, model, cases, mix, ZERO, value != 0);
    if (!value) {
        return;
    }
    code_bit(coder, model, cases, mix, BELOW, value < 0);
    int size = abs(value) - 1;
    for (int i = 0; i < RUN; i++) {
        code_bit(coder, model, cases, mix, ONES + i, size > i);
        if (size <= i) {
            return;
        }
    }
    unsigned rest = (unsigned)(size - RUN) + 1;
    int wide = 0;
    while (rest >> (wide + 1)) {
        wide++;
    }
    for (int i = 0; i <= wide; i++) {
        code_bit(coder, model, cases, mix, WIDTHS + i, i < wide);
    }
    for (int i = wide; i-- > 0;) {
        code_bit(coder, model, cases, mix, RESTS + i, rest >> i & 1U);
    }
}

/* --- the guess --- */

int guess_sum(const Guess *guess, const int *taps, size_t count)
{
    int64_t sum = 0;
    for (size_t i = 0; i < count; i++) {
        sum += (int64_t)guess->weights[i] * taps[i];
    }
    return (int)(sum / 4096);
}

void guess_learn(Guess *guess, const int *taps, size_t count, int miss, int haste)
{
    int64_t power = 64;
    for (size_t i = 0; i < count; i++) {
        power += (int64_t)taps[i] * taps[i];
    }
    for (size_t i = 0; i < count; i++) {
        guess->weights[i] = within(guess->weights[i] + (int64_t)miss * taps[i] * haste / power, WEIGHT_MOST);
    }
}

int code_side(int value)
{
    int size = abs(value), step = size > 17 ? 4 : size > 6 ? 3 : size > 2 ? 2 : size > 0;
    return value < 0 ? 4 - step : 4 + step;
}

int code_grade(int size)
{
    static const int marks[] = {0, 1, 2, 4, 6, 9, 14, 22, 36, 60, 110};
    int out = 0;
    while (out < (int)COUNT(marks) && size > marks[out]) {
        out++;
    }
    return out;
}

int code_step(int size)
{
    int out = code_grade(size);
    return out < 4 ? out : 4;
}
