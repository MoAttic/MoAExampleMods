#include "disc/codec.h"

enum {
    STATES = 12,
    PLACES = 4,            /* the low bits of the place in the output that a model depends on */
    LITERALS = 0x300,      /* chances of one literal coder */
    CONTEXT = 3,           /* the high bits of the byte before that choose the literal coder */
    FIRST_FAR = 14,        /* the first distance slot whose middle bits are not modelled */
    LOW_BITS = 4,
    EVEN = 1024,           /* half of the scale of a chance */
    SCALE_BITS = 11,
    LEARN = 5,
    SHORTEST = 2,
};

typedef uint16_t Chance;

typedef struct {
    Chance longer, longest, few[PLACES][8], some[PLACES][8], many[256];
} Lengths;

typedef struct {
    Chance match[STATES][PLACES], repeated[STATES], older[STATES], oldest[STATES], last[STATES], one[STATES][PLACES];
    Chance slot[4][64], near[128], low[1 << LOW_BITS], literal[1 << CONTEXT][LITERALS];
    Lengths fresh, again;
} Model;

typedef struct {
    Bytes in;
    size_t at;
    uint32_t range, code;
} Coder;

static unsigned next(Coder *c)
{
    NEED(c->at < c->in.size, "the LZMA stream ends early");
    return c->in.data[c->at++];
}

static void widen(Coder *c)
{
    if (c->range < 1u << 24) {
        c->range <<= 8;
        c->code = c->code << 8 | next(c);
    }
}

static unsigned decide(Coder *c, Chance *chance)
{
    widen(c);
    uint32_t bound = (c->range >> SCALE_BITS) * *chance;
    if (c->code < bound) {
        c->range = bound;
        *chance = (Chance)(*chance + ((2 * EVEN - *chance) >> LEARN));
        return 0;
    }
    c->range -= bound;
    c->code -= bound;
    *chance = (Chance)(*chance - (*chance >> LEARN));
    return 1;
}

static unsigned number(Coder *c, Chance *tree, unsigned bits)
{
    unsigned node = 1;
    for (unsigned i = 0; i < bits; i++) {
        node = node << 1 | decide(c, &tree[node]);
    }
    return node - (1u << bits);
}

/* A number whose low bit comes first. */
static unsigned turned_number(Coder *c, Chance *tree, unsigned bits)
{
    unsigned node = 1, out = 0;
    for (unsigned i = 0; i < bits; i++) {
        unsigned bit = decide(c, &tree[node]);
        node = node << 1 | bit;
        out |= bit << i;
    }
    return out;
}

static size_t length(Coder *c, Lengths *l, size_t place)
{
    if (!decide(c, &l->longer)) {
        return SHORTEST + number(c, l->few[place], 3);
    }
    if (!decide(c, &l->longest)) {
        return SHORTEST + 8 + number(c, l->some[place], 3);
    }
    return SHORTEST + 16 + number(c, l->many, 8);
}

static size_t distance(Coder *c, Model *m, size_t size)
{
    unsigned slot = number(c, m->slot[size - SHORTEST < 3 ? size - SHORTEST : 3], 6);
    if (slot < 4) {
        return slot;
    }
    unsigned bits = (slot >> 1) - 1;
    size_t out = (size_t)(2 | (slot & 1)) << bits;
    if (slot < FIRST_FAR) {
        return out + turned_number(c, m->near + out - slot, bits);
    }
    size_t middle = 0;
    for (unsigned i = 0; i < bits - LOW_BITS; i++) {
        widen(c);
        c->range >>= 1;
        bool high = c->code >= c->range;
        c->code -= high ? c->range : 0;
        middle = middle << 1 | high;
    }
    return out + (middle << LOW_BITS) + turned_number(c, m->low, LOW_BITS);
}

static uint8_t literal(Coder *c, Model *m, const uint8_t *out, size_t at, unsigned state, size_t back)
{
    Chance *tree = m->literal[at ? out[at - 1] >> (8 - CONTEXT) : 0];
    unsigned node = 1;
    if (state >= 7) { /* after a match the byte that would have followed it guides the first bits */
        unsigned guide = out[at - back - 1];
        for (bool same = true; same && node < 0x100;) {
            unsigned hint = guide >> 7 & 1, bit = decide(c, &tree[((1 + hint) << 8) + node]);
            guide <<= 1;
            node = node << 1 | bit;
            same = hint == bit;
        }
    }
    while (node < 0x100) {
        node = node << 1 | decide(c, &tree[node]);
    }
    return (uint8_t)node;
}

/* Reads a match that repeats one of the last four distances, and moves that distance to the front. Answers its length. */
static size_t repeat(Coder *c, Model *m, unsigned *state, size_t place, size_t back[static 4])
{
    unsigned which = 0;
    if (decide(c, &m->older[*state])) {
        which = decide(c, &m->oldest[*state]) ? 2 + decide(c, &m->last[*state]) : 1;
    } else if (!decide(c, &m->one[*state][place])) {
        *state = *state < 7 ? 9 : 11;
        return 1;
    }
    size_t chosen = back[which];
    memmove(back + 1, back, which * sizeof *back);
    back[0] = chosen;
    *state = *state < 7 ? 8 : 11;
    return length(c, &m->again, place);
}

void lzma_unpack(Bytes in, uint8_t *out, size_t size)
{
    static Model model;
    Chance *all = (Chance *)&model;
    for (size_t i = 0; i < sizeof model / sizeof *all; i++) {
        all[i] = EVEN;
    }
    Model *m = &model;
    Coder c = {.in = in, .range = UINT32_MAX};
    NEED(next(&c) == 0, "the LZMA stream does not start with zero");
    for (int i = 0; i < 4; i++) {
        c.code = c.code << 8 | next(&c);
    }
    size_t back[4] = {0}, at = 0;
    unsigned state = 0;
    while (at < size) {
        size_t place = at % PLACES;
        if (!decide(&c, &m->match[state][place])) {
            NEED(state < 7 || back[0] < at, "an LZMA match starts before the data");
            out[at] = literal(&c, m, out, at, state, back[0]);
            at++;
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        size_t run;
        if (!decide(&c, &m->repeated[state])) {
            memmove(back + 1, back, 3 * sizeof *back);
            run = length(&c, &m->fresh, place);
            back[0] = distance(&c, m, run);
            state = state < 7 ? 7 : 10;
        } else {
            run = repeat(&c, m, &state, place, back);
        }
        NEED(back[0] < at && run <= size - at, "an LZMA match leaves the data");
        for (; run; run--, at++) {
            out[at] = out[at - back[0] - 1];
        }
    }
}
