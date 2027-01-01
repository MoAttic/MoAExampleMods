#include "core/deflate.h"

enum {
    LITERALS = INFLATE_LITERALS, /* the codes of a literal, of the end of a block and of a length */
    LITERALS_USED = 286,
    DISTANCES = 30,
    LENGTHS = 29,
    WIDTH_CODES = 19, /* the codes that the widths of a table are packed in */
    END = 256,
    WIDEST = INFLATE_WIDEST,
    WIDEST_OF_WIDTHS = 7,
    FAST = INFLATE_FAST, /* bits that one look at a table decodes */
};
enum { STORED, FIXED, DYNAMIC }; /* the kinds of a block */
enum { AGAIN = 16, ZEROS = 17, MANY_ZEROS = 18 };

typedef struct {
    uint16_t base;
    uint8_t extra;
} Step;
static const Step LENGTH_STEPS[LENGTHS] = {{3, 0},  {4, 0},  {5, 0},  {6, 0},  {7, 0},  {8, 0},  {9, 0},  {10, 0},  {11, 1},  {13, 1},
                                           {15, 1}, {17, 1}, {19, 2}, {23, 2}, {27, 2}, {31, 2}, {35, 3}, {43, 3},  {51, 3},  {59, 3},
                                           {67, 4}, {83, 4}, {99, 4}, {115, 4}, {131, 5}, {163, 5}, {195, 5}, {227, 5}, {258, 0}};
static const Step DISTANCE_STEPS[DISTANCES] = {{1, 0},     {2, 0},     {3, 0},     {4, 0},     {5, 1},      {7, 1},
                                               {9, 2},     {13, 2},    {17, 3},    {25, 3},    {33, 4},     {49, 4},
                                               {65, 5},    {97, 5},    {129, 6},   {193, 6},   {257, 7},    {385, 7},
                                               {513, 8},   {769, 8},   {1025, 9},  {1537, 9},  {2049, 10},  {3073, 10},
                                               {4097, 11}, {6145, 11}, {8193, 12}, {12289, 12}, {16385, 13}, {24577, 13}};
static const uint8_t WIDTH_ORDER[WIDTH_CODES] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

/* Eight bytes in one step, each through a table of its own. */
uint32_t crc32_add(uint32_t crc, Bytes data)
{
    enum { STEP = 8, VALUES = 256 };
    static thread_local uint32_t tables[STEP][VALUES];
    if (!tables[0][1]) {
        for (uint32_t i = 0; i < VALUES; i++) {
            uint32_t value = i;
            for (int bit = 0; bit < 8; bit++) {
                value = value >> 1 ^ (value & 1 ? 0xEDB88320 : 0);
            }
            tables[0][i] = value;
        }
        for (size_t k = 1; k < STEP; k++) {
            for (size_t i = 0; i < VALUES; i++) {
                tables[k][i] = tables[k - 1][i] >> 8 ^ tables[0][tables[k - 1][i] & 0xFF];
            }
        }
    }
    crc = ~crc;
    size_t at = 0;
    for (; data.size - at >= STEP; at += STEP) {
        const uint32_t low = crc ^ le32(data, at), high = le32(data, at + 4);
        crc = tables[7][low & 0xFF] ^ tables[6][low >> 8 & 0xFF] ^ tables[5][low >> 16 & 0xFF] ^ tables[4][low >> 24] ^
              tables[3][high & 0xFF] ^ tables[2][high >> 8 & 0xFF] ^ tables[1][high >> 16 & 0xFF] ^ tables[0][high >> 24];
    }
    for (; at < data.size; at++) {
        crc = crc >> 8 ^ tables[0][(crc ^ data.data[at]) & 0xFF];
    }
    return ~crc;
}

static uint32_t turned(uint32_t code, unsigned width)
{
    uint32_t out = 0;
    for (unsigned i = 0; i < width; i++) {
        out = out << 1 | (code >> i & 1);
    }
    return out;
}

/* ---- reading ---- */

typedef Inflater Reader;
typedef InflateCode Code;

/* Takes the next part of a stream that is fed. False at its end. */
static bool feed(Reader *r)
{
    if (!r->feed) {
        return false;
    }
    r->taken += r->in.size;
    r->in = r->feed(r->context);
    r->at = 0;
    return r->in.size > 0;
}

static void fill(Reader *r)
{
    while (r->count <= 56 && (r->at < r->in.size || feed(r))) {
        r->held |= (uint64_t)r->in.data[r->at++] << r->count;
        r->count += 8;
    }
}

static void drop(Reader *r, unsigned count)
{
    if (count > r->count) {
        r->broken = true;
        r->held = 0;
        r->count = 0;
        return;
    }
    r->held >>= count;
    r->count -= count;
}

static unsigned take(Reader *r, unsigned count)
{
    fill(r);
    unsigned out = (unsigned)(r->held & ((1u << count) - 1));
    drop(r, count);
    return r->broken ? 0 : out;
}

/* A code with a gap is good for a table of at most one symbol, unless it has to be whole. */
static bool code_make(Code *code, const uint8_t *widths, size_t count, bool whole)
{
    *code = (Code){0};
    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        code->counts[widths[i]] += widths[i] != 0;
        used += widths[i] != 0;
    }
    int left = 1;
    uint16_t starts[WIDEST + 2] = {0};
    for (unsigned width = 1; width <= WIDEST; width++) {
        left = 2 * left - code->counts[width];
        if (left < 0) {
            return false;
        }
        starts[width + 1] = (uint16_t)(starts[width] + code->counts[width]);
    }
    if (left && (whole || used > 1)) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        if (widths[i]) {
            code->symbols[starts[widths[i]]++] = (uint16_t)i;
        }
    }
    uint32_t next = 0;
    size_t index = 0;
    for (unsigned width = 1; width <= FAST; width++, next <<= 1) {
        for (size_t i = 0; i < code->counts[width]; i++, next++, index++) {
            for (size_t at = turned(next, width); at < 1 << FAST; at += (size_t)1 << width) {
                code->fast[at] = (uint16_t)(code->symbols[index] << 4 | width);
            }
        }
    }
    return true;
}

static unsigned decode(Reader *r, const Code *code)
{
    fill(r);
    unsigned found = code->fast[r->held & ((1 << FAST) - 1)];
    if (found) {
        drop(r, found & 15);
        return found >> 4;
    }
    int value = 0, first = 0, index = 0;
    for (unsigned width = 1; width <= WIDEST; width++) {
        value |= (int)(r->held >> (width - 1) & 1);
        int count = code->counts[width];
        if (value - first < count) {
            drop(r, width);
            return code->symbols[index + value - first];
        }
        index += count;
        first = (first + count) << 1;
        value <<= 1;
    }
    r->broken = true;
    return 0;
}

static void open_stored(Reader *r)
{
    drop(r, r->count % 8);
    unsigned size = take(r, 16), check = take(r, 16);
    r->broken = r->broken || size != (check ^ 0xFFFF);
    r->stored = size;
    r->phase = INFLATE_STORED;
}

static void read_stored(Reader *r)
{
    while (r->stored && r->made < r->room) {
        if (r->count) { /* the bytes that are held come first */
            r->out[r->made++] = (uint8_t)(r->held & 0xFF);
            drop(r, 8);
            r->stored--;
            continue;
        }
        if (r->at == r->in.size && !feed(r)) {
            r->broken = true;
            return;
        }
        size_t size = r->in.size - r->at;
        size = size < r->stored ? size : r->stored;
        size = size < r->room - r->made ? size : r->room - r->made;
        memcpy(r->out + r->made, r->in.data + r->at, size);
        r->at += size;
        r->made += size;
        r->stored -= size;
    }
    r->phase = r->stored ? INFLATE_STORED : INFLATE_BETWEEN;
}

static void copy_match(Reader *r)
{
    for (; r->match && r->made < r->room; r->match--, r->made++) {
        r->out[r->made] = r->out[r->made - r->back];
    }
}

static void read_match(Reader *r, unsigned symbol)
{
    if (symbol - END - 1 >= LENGTHS) {
        r->broken = true;
        return;
    }
    const Step length = LENGTH_STEPS[symbol - END - 1];
    size_t size = length.base + take(r, length.extra);
    unsigned code = decode(r, &r->distances);
    if (r->broken || code >= DISTANCES) {
        r->broken = true;
        return;
    }
    size_t back = DISTANCE_STEPS[code].base + take(r, DISTANCE_STEPS[code].extra);
    if (r->broken || back > r->made) {
        r->broken = true;
        return;
    }
    r->match = size;
    r->back = back;
    copy_match(r);
}

/* Reads symbols to the end of the block or of the room. A stream that is not fed has to end inside the room. */
static void read_symbols(Reader *r)
{
    copy_match(r);
    while (!r->broken && !r->match && (r->made < r->room || !r->feed)) {
        unsigned symbol = decode(r, &r->literals);
        if (r->broken) {
            return;
        }
        if (symbol == END) {
            r->phase = INFLATE_BETWEEN;
            return;
        }
        if (symbol > END) {
            read_match(r, symbol);
        } else if (r->made < r->room) {
            r->out[r->made++] = (uint8_t)symbol;
        } else {
            r->broken = true;
        }
    }
}

static void open_fixed(Reader *r)
{
    uint8_t widths[LITERALS];
    for (size_t i = 0; i < LITERALS; i++) {
        widths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
    }
    bool good = code_make(&r->literals, widths, LITERALS, true);
    memset(widths, 5, 32); /* two codes of the 32 are never used */
    good = code_make(&r->distances, widths, 32, true) && good;
    r->broken = r->broken || !good;
    r->phase = INFLATE_SYMBOLS;
}

/* The widths of both tables of a block stand as one run. */
static void read_widths(Reader *r, uint8_t *widths, size_t total)
{
    uint8_t own[WIDTH_CODES] = {0};
    unsigned given = take(r, 4) + 4;
    for (size_t i = 0; i < given; i++) {
        own[WIDTH_ORDER[i]] = (uint8_t)take(r, 3);
    }
    Code code;
    r->broken = r->broken || !code_make(&code, own, WIDTH_CODES, true);
    for (size_t at = 0; at < total && !r->broken;) {
        unsigned symbol = decode(r, &code);
        if (symbol < AGAIN) {
            widths[at++] = (uint8_t)symbol;
            continue;
        }
        unsigned count = symbol == AGAIN ? 3 + take(r, 2) : symbol == ZEROS ? 3 + take(r, 3) : 11 + take(r, 7);
        if (r->broken || count > total - at || (symbol == AGAIN && !at)) {
            r->broken = true;
            return;
        }
        memset(widths + at, symbol == AGAIN ? widths[at - 1] : 0, count);
        at += count;
    }
}

static void open_dynamic(Reader *r)
{
    size_t literal_count = take(r, 5) + 257, distance_count = take(r, 5) + 1;
    uint8_t widths[LITERALS + 32] = {0};
    if (r->broken || literal_count > LITERALS_USED || distance_count > DISTANCES) {
        r->broken = true;
        return;
    }
    read_widths(r, widths, literal_count + distance_count);
    if (r->broken || !widths[END] || !code_make(&r->literals, widths, literal_count, false) ||
        !code_make(&r->distances, widths + literal_count, distance_count, false)) {
        r->broken = true;
        return;
    }
    r->phase = INFLATE_SYMBOLS;
}

static void open_block(Reader *r)
{
    if (r->last) {
        r->phase = INFLATE_DONE;
        return;
    }
    r->last = take(r, 1);
    switch (take(r, 2)) {
    case STORED:
        open_stored(r);
        break;
    case FIXED:
        open_fixed(r);
        break;
    case DYNAMIC:
        open_dynamic(r);
        break;
    default:
        r->broken = true;
    }
}

/* One step: the head of a block, or its bytes as far as the room goes. */
static void step(Reader *r)
{
    switch (r->phase) {
    case INFLATE_BETWEEN:
        open_block(r);
        break;
    case INFLATE_STORED:
        read_stored(r);
        break;
    case INFLATE_SYMBOLS:
        read_symbols(r);
        break;
    case INFLATE_DONE:
        break;
    }
}

bool deflate_read(Bytes stream, uint8_t *out, size_t room, size_t *made, size_t *used)
{
    Reader r = {.in = stream, .out = out, .room = room};
    while (!r.broken && r.phase != INFLATE_DONE) {
        step(&r);
        r.broken = r.broken || (r.made == r.room && (r.match || (r.phase == INFLATE_STORED && r.stored)));
    }
    *made = r.made;
    if (used) {
        *used = r.at - r.count / 8;
    }
    return !r.broken;
}

void inflate_start(Inflater *r, Bytes (*next)(void *context), void *context, unsigned skip)
{
    *r = (Inflater){.feed = next, .context = context};
    (void)take(r, skip);
}

size_t inflate_some(Inflater *r, uint8_t *out, size_t from, size_t to, bool pauses)
{
    r->out = out;
    r->made = from;
    r->room = to;
    do {
        step(r);
    } while (!r->broken && r->made < r->room && r->phase != INFLATE_DONE && !(pauses && r->phase == INFLATE_BETWEEN));
    return r->made;
}

uint64_t inflate_place(const Inflater *r) { return 8 * (r->taken + r->at) - r->count; }

/* ---- writing ---- */

enum { WINDOW = 1 << 15, HASHES = 1 << 15, SHORTEST = 3, LONGEST = 258, TRIES = 1024, TOKENS = 1 << 15 };

typedef struct {
    Buffer out;
    uint64_t held;
    unsigned count;
} Writer;

static void give(Writer *w, uint32_t value, unsigned count)
{
    w->held |= (uint64_t)value << w->count;
    for (w->count += count; w->count >= 8; w->count -= 8) {
        put_u8(&w->out, (unsigned)(w->held & 0xFF));
        w->held >>= 8;
    }
}

/* A literal, or a length with its distance. */
typedef struct {
    uint16_t value, distance;
} Token;

static size_t step_of(const Step *steps, size_t count, unsigned value)
{
    while (steps[count - 1].base > value) {
        count--;
    }
    return count - 1;
}

/* Joins the two lightest nodes until one is left. Answers the width of the widest code. */
static unsigned tree_widths(const uint32_t *weights, size_t count, uint8_t *widths)
{
    uint64_t weight[2 * LITERALS];
    uint16_t parent[2 * LITERALS] = {0}, live[LITERALS];
    uint8_t depth[2 * LITERALS] = {0};
    size_t nodes = count, left = 0;
    for (size_t i = 0; i < count; i++) {
        weight[i] = weights[i];
        if (weights[i]) {
            live[left++] = (uint16_t)i;
        }
    }
    while (left > 1) {
        for (size_t end = left; end > left - 2; end--) { /* moves the lightest to the end, twice */
            size_t least = 0;
            for (size_t i = 1; i < end; i++) {
                least = weight[live[i]] < weight[live[least]] ? i : least;
            }
            uint16_t held = live[end - 1];
            live[end - 1] = live[least];
            live[least] = held;
        }
        weight[nodes] = weight[live[left - 1]] + weight[live[left - 2]];
        parent[live[left - 1]] = parent[live[left - 2]] = (uint16_t)nodes;
        live[left - 2] = (uint16_t)nodes++;
        left--;
    }
    unsigned widest = 0;
    for (size_t i = nodes - 1; i-- > 0;) { /* a parent stands behind its children */
        if (i >= count || weights[i]) {
            depth[i] = (uint8_t)(depth[parent[i]] + 1);
        }
        if (i < count) {
            widths[i] = depth[i];
            widest = depth[i] > widest ? depth[i] : widest;
        }
    }
    return widest;
}

/* The widths of a whole code within a limit. Weights that give wider ones are made more alike. */
static void find_widths(const uint32_t *counts, size_t count, unsigned most, uint8_t *widths)
{
    uint32_t weights[LITERALS];
    size_t used = 0;
    for (size_t i = 0; i < count; i++) {
        weights[i] = counts[i];
        used += counts[i] != 0;
    }
    for (size_t i = 0; used < 2; i++) {
        if (!weights[i]) {
            weights[i] = 1;
            used++;
        }
    }
    while (tree_widths(weights, count, widths) > most) {
        for (size_t i = 0; i < count; i++) {
            weights[i] = weights[i] / 2 + weights[i] % 2;
        }
    }
}

static void find_codes(const uint8_t *widths, size_t count, uint16_t *codes)
{
    uint32_t next = 0;
    for (unsigned width = 1; width <= WIDEST; width++, next <<= 1) {
        for (size_t i = 0; i < count; i++) {
            if (widths[i] == width) {
                codes[i] = (uint16_t)turned(next++, width);
            }
        }
    }
}

/* A symbol of the packed widths with what stands behind it. */
typedef struct {
    uint8_t symbol, rest;
} WidthToken;

static size_t pack_widths(const uint8_t *widths, size_t total, WidthToken *out)
{
    size_t count = 0;
    for (size_t at = 0; at < total;) {
        const uint8_t width = widths[at];
        const size_t most = width ? 7 : 138;
        size_t run = 1;
        while (run < most && at + run < total && widths[at + run] == width) {
            run++;
        }
        if (!width && run >= 3) {
            out[count++] = run < 11 ? (WidthToken){ZEROS, (uint8_t)(run - 3)} : (WidthToken){MANY_ZEROS, (uint8_t)(run - 11)};
        } else if (width && run >= 4) {
            out[count++] = (WidthToken){width, 0};
            out[count++] = (WidthToken){AGAIN, (uint8_t)(run - 4)};
        } else {
            out[count++] = (WidthToken){width, 0};
            run = 1;
        }
        at += run;
    }
    return count;
}

static void write_widths(Writer *w, const uint8_t *literals, const uint8_t *distances)
{
    size_t literal_count = LITERALS_USED, distance_count = DISTANCES, given = WIDTH_CODES;
    while (literal_count > END + 1 && !literals[literal_count - 1]) {
        literal_count--;
    }
    while (distance_count > 1 && !distances[distance_count - 1]) {
        distance_count--;
    }
    uint8_t joined[LITERALS + DISTANCES], widths[WIDTH_CODES];
    memcpy(joined, literals, literal_count);
    memcpy(joined + literal_count, distances, distance_count);
    WidthToken tokens[LITERALS + DISTANCES];
    size_t count = pack_widths(joined, literal_count + distance_count, tokens);
    uint32_t counts[WIDTH_CODES] = {0};
    for (size_t i = 0; i < count; i++) {
        counts[tokens[i].symbol]++;
    }
    uint16_t codes[WIDTH_CODES];
    find_widths(counts, WIDTH_CODES, WIDEST_OF_WIDTHS, widths);
    find_codes(widths, WIDTH_CODES, codes);
    while (given > 4 && !widths[WIDTH_ORDER[given - 1]]) {
        given--;
    }
    give(w, (uint32_t)(literal_count - END - 1), 5);
    give(w, (uint32_t)(distance_count - 1), 5);
    give(w, (uint32_t)(given - 4), 4);
    for (size_t i = 0; i < given; i++) {
        give(w, widths[WIDTH_ORDER[i]], 3);
    }
    for (size_t i = 0; i < count; i++) {
        const unsigned symbol = tokens[i].symbol;
        give(w, codes[symbol], widths[symbol]);
        give(w, tokens[i].rest, symbol == AGAIN ? 2 : symbol == ZEROS ? 3 : symbol == MANY_ZEROS ? 7 : 0);
    }
}

static void write_block(Writer *w, const Token *tokens, size_t count, bool last)
{
    uint32_t literal_counts[LITERALS_USED] = {[END] = 1}, distance_counts[DISTANCES] = {0};
    for (size_t i = 0; i < count; i++) {
        if (tokens[i].distance) {
            literal_counts[END + 1 + step_of(LENGTH_STEPS, LENGTHS, tokens[i].value)]++;
            distance_counts[step_of(DISTANCE_STEPS, DISTANCES, tokens[i].distance)]++;
        } else {
            literal_counts[tokens[i].value]++;
        }
    }
    uint8_t literal_widths[LITERALS_USED], distance_widths[DISTANCES];
    uint16_t literals[LITERALS_USED], distances[DISTANCES];
    find_widths(literal_counts, LITERALS_USED, WIDEST, literal_widths);
    find_widths(distance_counts, DISTANCES, WIDEST, distance_widths);
    find_codes(literal_widths, LITERALS_USED, literals);
    find_codes(distance_widths, DISTANCES, distances);
    give(w, last, 1);
    give(w, DYNAMIC, 2);
    write_widths(w, literal_widths, distance_widths);
    for (size_t i = 0; i < count; i++) {
        const Token token = tokens[i];
        if (!token.distance) {
            give(w, literals[token.value], literal_widths[token.value]);
            continue;
        }
        size_t length = step_of(LENGTH_STEPS, LENGTHS, token.value), back = step_of(DISTANCE_STEPS, DISTANCES, token.distance);
        give(w, literals[END + 1 + length], literal_widths[END + 1 + length]);
        give(w, (uint32_t)token.value - LENGTH_STEPS[length].base, LENGTH_STEPS[length].extra);
        give(w, distances[back], distance_widths[back]);
        give(w, (uint32_t)token.distance - DISTANCE_STEPS[back].base, DISTANCE_STEPS[back].extra);
    }
    give(w, literals[END], literal_widths[END]);
}

/* The places of each three bytes, newest first. A place is stored plus one. */
typedef struct {
    Bytes data;
    uint32_t *newest, *older;
} Finder;

static size_t hash_at(const uint8_t *at)
{
    uint32_t three = (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16;
    return three * 2654435761u >> 17;
}

static void remember(Finder *f, size_t at)
{
    if (at + SHORTEST <= f->data.size) {
        uint32_t *newest = &f->newest[hash_at(f->data.data + at)];
        f->older[at % WINDOW] = *newest;
        *newest = (uint32_t)at + 1;
    }
}

/* The longest earlier run that the bytes at a place repeat, as a token, or a token without a distance. */
static Token find_match(const Finder *f, size_t at)
{
    Token best = {0};
    const size_t left = f->data.size - at, most = left < LONGEST ? left : LONGEST;
    if (most < SHORTEST) {
        return best;
    }
    const uint8_t *here = f->data.data + at;
    uint32_t place = f->newest[hash_at(here)];
    for (size_t tries = TRIES; place && tries-- && at - (place - 1) <= WINDOW && best.value < most; place = f->older[(place - 1) % WINDOW]) {
        const uint8_t *there = f->data.data + place - 1;
        size_t size = 0;
        if (there[best.value] == here[best.value]) {
            while (size < most && there[size] == here[size]) {
                size++;
            }
        }
        if (size >= SHORTEST && size > best.value) {
            best = (Token){(uint16_t)size, (uint16_t)(here - there)};
        }
    }
    return best;
}

Bytes deflate_write(Bytes data)
{
    NEED(data.size < UINT32_MAX, "%zu bytes are too many for one stream", data.size);
    Finder finder = {data, mem(HASHES, sizeof(uint32_t)), mem(WINDOW, sizeof(uint32_t))};
    Token *tokens = mem(TOKENS, sizeof *tokens);
    Writer writer = {0};
    size_t count = 0;
    Token match = find_match(&finder, 0);
    for (size_t at = 0; at < data.size;) {
        remember(&finder, at);
        Token next = find_match(&finder, at + 1);
        if (match.distance && next.value <= match.value) {
            tokens[count++] = match;
            for (size_t end = at + match.value; ++at < end;) {
                remember(&finder, at);
            }
            next = find_match(&finder, at);
        } else {
            tokens[count++] = (Token){.value = data.data[at++]};
        }
        match = next;
        if (count == TOKENS) {
            write_block(&writer, tokens, count, false);
            count = 0;
        }
    }
    write_block(&writer, tokens, count, true);
    give(&writer, 0, 7); /* fills the last byte */
    return bytes_of(&writer.out);
}
