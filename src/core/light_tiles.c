#include "core/light_tiles.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>

#include "core/light_code.h"
#include "core/deflate.h"

enum {
    COLOURS = 3,
    CHANNELS = TEXEL_BYTES - COLOURS,
    VALUES = PROBE_BYTES - 1, /* the numbers of a probe */
    SIDES = 8,                /* the probes beside one that are written before it */
    LONGEST = 63,             /* letters of the name of a lamp */
    DIGEST = 64,
    COLOUR_MOST = 60,         /* the bits after which the views learn no slower */
    AIR_MOST = 250,
    COLOUR_HASTE = 1024, /* how fast the guesses learn */
    AIR_HASTE = 512,
};

/* The colour that is written first tells most about the others, and is green. */
static const int COLOUR_ORDER[COLOURS] = {1, 0, 2};
/* How many cases each view has. */
static const int COLOUR_CASES[] = {3 * 12 * 5, 3 * 12 * 12, 3 * 9 * 9 * 3, 3 * 9 * 9 * 3, 3 * 32 * 3, 3 * 9 * 9 * 9};
static const int OPEN_CASES[] = {CHANNELS * 12, 9 * 9 * 9, 12 * 3 * 3, 9 * 9 * 9};
static const int ANY_CASES[] = {CHANNELS + 1};
static const int CHANGED_CASES[] = {16};
static const int CHANGE_CASES[] = {TEXEL_BYTES, 9};
static const int MARK_CASES[] = {256, 64};
static const int AIR_CASES[] = {VALUES * 12, VALUES * 12 * 5, VALUES * 9 * 5, 12 * 9 * 9 * 9, VALUES * 32, 12 * 12 * 12};
static const int AIR_CHANGE_CASES[] = {PROBE_BYTES, 9};

/* What the coder looks at before it writes a value. */
typedef struct {
    int cases[CODE_VIEWS], mix, base; /* the value is written as what it differs from the base */
    int taps[CODE_TAPS], from, lean;  /* the guess adds its lean, in sixteenths, to from */
    size_t tap_count;
} Look;

static int clipped(int value) { return value < 0 ? 0 : value > 255 ? 255 : value; }

/* The value on the slope that three neighbours make, or at the edge that runs through them. */
static int middle_of(int west, int north, int corner)
{
    int low = west < north ? west : north, high = west < north ? north : west;
    return corner >= high ? low : corner <= low ? high : west + north - corner;
}

/* Asks the guess, and takes what it says as the base. */
static void ask(Look *look, const Guess *guess)
{
    look->lean = guess_sum(guess, look->taps, look->tap_count);
    look->base = clipped(look->from + (look->lean >= 0 ? look->lean + 8 : look->lean - 7) / 16);
}

/* --- the walls --- */

/* The values beside a texel that stand before it. One that lies outside of the wall takes the value of the nearest. */
typedef struct {
    int west, north, corner, east, far_west, far_north;
} Around;

static Around around_of(const uint8_t *at, int x, int y, int wide)
{
    ptrdiff_t row = (ptrdiff_t)wide * TEXEL_BYTES;
    Around out = {.west = x ? at[-TEXEL_BYTES] : y ? at[-row] : 0};
    out.north = y ? at[-row] : out.west;
    out.corner = x && y ? at[-row - TEXEL_BYTES] : out.north;
    out.east = y && x + 1 < wide ? at[-row + TEXEL_BYTES] : out.north;
    out.far_west = x > 1 ? at[-2 * TEXEL_BYTES] : out.west;
    out.far_north = y > 1 ? at[-2 * row] : out.north;
    return out;
}

static int busy_of(const Around *near) { return abs(near->west - near->corner) + abs(near->north - near->corner) + abs(near->east - near->north); }

/* number is that of the colour in COLOUR_ORDER, seen is what the colours before it differ from their slope, and missed is what the coder wrote
 * for this colour beside the texel. */
static void look_at_colour(Look *look, const Guess *guess, const uint8_t *texel, int x, int y, int wide, int number, const int *seen, int missed)
{
    Around near = around_of(texel + COLOUR_ORDER[number], x, y, wide);
    size_t count = 0;
    look->from = (near.west + near.north) / 2;
    const int own[] = {near.west, near.north, near.corner, near.east, near.far_west, near.far_north};
    for (size_t i = 0; i < COUNT(own); i++) {
        look->taps[count++] = own[i] - look->from;
    }
    for (int before = 0; before < number; before++) {
        const uint8_t *other = texel + COLOUR_ORDER[before];
        Around there = around_of(other, x, y, wide);
        const int values[] = {*other, there.west, there.north, there.corner, there.east};
        for (size_t i = 0; i < COUNT(values); i++) {
            look->taps[count++] = values[i] - (there.west + there.north) / 2;
        }
    }
    look->tap_count = count;
    ask(look, guess);
    int first = number ? seen[0] : 0, second = number > 1 ? seen[1] : 0, busy = busy_of(&near), base = look->base;
    int slope = clipped(middle_of(near.west, near.north, near.corner) + (number > 1 ? (first + second) / 2 : first));
    int rest = look->lean - 16 * (base - look->from), part = rest < -2 ? 0 : rest > 2 ? 2 : 1;
    look->cases[0] = (number * 12 + code_grade(busy)) * 5 + code_step(abs(first));
    look->cases[1] = (number * 12 + code_grade(missed)) * 12 + code_grade(abs(first) + abs(second));
    look->cases[2] = ((number * 9 + code_side(near.west - base)) * 9 + code_side(near.north - base)) * 3 + part;
    look->cases[3] = ((number * 9 + code_side(first)) * 9 + code_side(second)) * 3 + (missed > 8 ? 2 : missed > 1);
    look->cases[4] = (number * 32 + base / 8) * 3 + (busy > 14 ? 2 : busy > 3);
    look->cases[5] = ((number * 9 + code_side(slope - base)) * 9 + code_side(near.east - base)) * 9 + code_side(near.corner - base);
    look->mix = number * 6 + (busy > 60 ? 5 : busy > 22 ? 4 : busy > 9 ? 3 : busy > 4 ? 2 : busy > 1);
}

/* The four channels hold mostly nothing or all of it. */
static int band_of(int value) { return value == 0 ? 0 : value == 255 ? 2 : 1; }

static void look_at_open(Look *look, const uint8_t *at, int x, int y, int wide, int channel, int missed)
{
    Around near = around_of(at, x, y, wide);
    int base = middle_of(near.west, near.north, near.corner);
    look->base = base;
    look->cases[0] = channel * 12 + code_grade(busy_of(&near));
    look->cases[1] = (code_side(near.west - base) * 9 + code_side(near.north - base)) * 9 + code_side(near.east - base);
    look->cases[2] = (code_grade(missed) * 3 + band_of(near.west)) * 3 + band_of(near.north);
    look->cases[3] = (code_side(near.far_west - base) * 9 + code_side(near.far_north - base)) * 9 + code_side(near.corner - base);
    look->mix = band_of(base);
}

typedef struct {
    Coder coder;
    CodeModel colour, open, any, changed, change;
    Guess guesses[COLOURS];
} WallWriter;

/* What was written beside a texel for one of its values, without its side. */
static int missed_beside(const int16_t *missed, int x, int y, int wide)
{
    return (x ? abs(missed[-TEXEL_BYTES]) : 0) + (y ? abs(missed[-(ptrdiff_t)wide * TEXEL_BYTES]) : 0);
}

static void write_wall(WallWriter *writer, const uint8_t *texels, int16_t *missed, const int size[static 2])
{
    int wide = size[0], count = size[0] * size[1];
    Look look = {0};
    for (int i = 0; i < count; i++) {
        const uint8_t *texel = texels + (size_t)i * TEXEL_BYTES;
        int seen[COLOURS], x = i % wide, y = i / wide;
        for (int c = 0; c < COLOURS; c++) {
            int k = COLOUR_ORDER[c];
            int16_t *mine = missed + (size_t)i * TEXEL_BYTES + k;
            look_at_colour(&look, &writer->guesses[c], texel, x, y, wide, c, seen, missed_beside(mine, x, y, wide));
            *mine = (int16_t)(texel[k] - look.base);
            code_number(&writer->coder, &writer->colour, look.cases, look.mix, *mine);
            guess_learn(&writer->guesses[c], look.taps, look.tap_count, 16 * (texel[k] - look.from) - look.lean, COLOUR_HASTE);
            Around near = around_of(texel + k, x, y, wide);
            seen[c] = texel[k] - middle_of(near.west, near.north, near.corner);
        }
    }
    for (int c = 0; c < CHANNELS; c++) {
        bool any = false;
        for (int i = 0; i < count; i++) {
            any = any || texels[(size_t)i * TEXEL_BYTES + COLOURS + (size_t)c];
        }
        code_bit(&writer->coder, &writer->any, &c, 0, 0, any);
        for (int i = 0; any && i < count; i++) {
            size_t at = (size_t)i * TEXEL_BYTES + COLOURS + (size_t)c;
            look_at_open(&look, texels + at, i % wide, i / wide, wide, c, missed_beside(missed + at, i % wide, i / wide, wide));
            missed[at] = (int16_t)(texels[at] - look.base);
            code_number(&writer->coder, &writer->open, look.cases, look.mix, missed[at]);
        }
    }
}

/* Writes what differs in a row of bytes. */
static void write_change(Coder *coder, CodeModel *model, const uint8_t *before, const uint8_t *now, int count)
{
    int last = 0;
    for (int k = 0; k < count; k++) {
        const int cases[] = {k, code_side(last)};
        last = now[k] - before[k];
        code_number(coder, model, cases, 0, last);
    }
}

/* Writes what a build has other than the first. */
static void write_wall_change(WallWriter *writer, const uint8_t *before, const uint8_t *now, const int size[static 2])
{
    static const int whole = CHANNELS; /* the case of a wall as a whole, beside those of the channels */
    int wide = size[0];
    size_t count = (size_t)size[0] * (size_t)size[1];
    bool any = memcmp(before, now, count * TEXEL_BYTES) != 0;
    code_bit(&writer->coder, &writer->any, &whole, 0, 0, any);
    bool *differs = mem(count + 1, sizeof *differs);
    for (size_t i = 0; any && i < count; i++) {
        size_t x = i % (size_t)wide, y = i / (size_t)wide, at = i * TEXEL_BYTES;
        int beside = (x && differs[i - 1]) | (y && differs[i - (size_t)wide]) << 1 | (x && y && differs[i - (size_t)wide - 1]) << 2 |
                     (y && x + 1 < (size_t)wide && differs[i - (size_t)wide + 1]) << 3;
        differs[i] = memcmp(before + at, now + at, TEXEL_BYTES) != 0;
        code_bit(&writer->coder, &writer->changed, &beside, 0, 0, differs[i]);
        if (differs[i]) {
            write_change(&writer->coder, &writer->change, before + at, now + at, TEXEL_BYTES);
        }
    }
}

/* A chart with what it is sorted by. */
typedef struct {
    double key[11];
    size_t number;
} Placed;

static int by_key(const void *a, const void *b)
{
    const Placed *x = a, *y = b;
    for (size_t i = 0; i < COUNT(x->key); i++) {
        if (x->key[i] != y->key[i]) {
            return x->key[i] < y->key[i] ? -1 : 1;
        }
    }
    return (x->number > y->number) - (x->number < y->number);
}

size_t *light_tiles_order(const Charts *charts)
{
    Placed *rows = mem(charts->count, sizeof *rows);
    size_t *out = mem(charts->count, sizeof *out);
    for (size_t i = 0; i < charts->count; i++) {
        const Chart *chart = &charts->items[i];
        rows[i] = (Placed){.key = {-chart->size[1], -chart->size[0]}, .number = i};
        for (int k = 0; k < 3; k++) {
            double low = INFINITY, high = -INFINITY;
            for (size_t c = 0; c < 3 * chart->members.count; c++) {
                double at = charts->faces->items[chart->members.items[c / 3]].corner[c % 3].v[k];
                low = fmin(low, at);
                high = fmax(high, at);
            }
            rows[i].key[2 + k] = low;
            rows[i].key[5 + k] = high;
            rows[i].key[8 + k] = chart->normal.v[k];
        }
    }
    qsort(rows, charts->count, sizeof *rows, by_key);
    for (size_t i = 0; i < charts->count; i++) {
        out[i] = rows[i].number;
    }
    return out;
}

/* --- the air --- */

/* The probes beside one that stand before it, as how far back each lies, and which of them are open. */
typedef struct {
    ptrdiff_t back[SIDES];
    int open, far;
} Beside;

static Beside beside_of(const uint8_t *probe, size_t number, const size_t count[static 3])
{
    static const int steps[SIDES][3] = {{-1, 0, 0}, {0, -1, 0}, {0, 0, -1}, {-1, -1, 0}, {-1, 0, -1}, {0, -1, -1}, {1, -1, 0}, {1, 0, -1}};
    const size_t place[3] = {number % count[0], number / count[0] % count[1], number / count[0] / count[1]};
    const ptrdiff_t along[3] = {1, (ptrdiff_t)count[0], (ptrdiff_t)(count[0] * count[1])};
    Beside out = {0};
    for (int s = 0; s < SIDES; s++) {
        bool inside = true;
        for (int k = 0; k < 3; k++) {
            inside = inside && (steps[s][k] >= 0 || place[k]) && (steps[s][k] <= 0 || place[k] + 1 < count[k]);
            out.back[s] += steps[s][k] * along[k];
        }
        out.open |= (inside && probe[out.back[s] * PROBE_BYTES]) << s;
    }
    for (int k = 0; k < 3; k++) {
        out.far |= (place[k] > 1 && probe[-2 * along[k] * PROBE_BYTES]) << k;
    }
    out.far |= (out.open & 7) << 3;
    return out;
}

/* What the coder knows of a probe at work. */
typedef struct {
    int above[VALUES]; /* how much each value lies above the mean of those beside it */
    int recent;        /* how much was missed of late, in quarters */
} Kept;

static void look_at_air(Look *look, const Guess *guess, const uint8_t *values, const int16_t *missed, const Beside *beside, const Kept *kept, int v)
{
    int sum = 0, near = 0, least = 255, most = 0, around = 0;
    for (int s = 0; s < 3; s++) {
        bool open = beside->open >> s & 1;
        int value = open ? values[beside->back[s] * PROBE_BYTES + v] : 0;
        sum += value;
        near += open;
        least = open && value < least ? value : least;
        most = open && value > most ? value : most;
        around += open ? abs(missed[beside->back[s] * VALUES + v]) : 2;
    }
    int spread = near > 1 ? most - least : 6;
    for (int s = 3; !(beside->open & 7) && s < SIDES; s++) {
        sum += beside->open >> s & 1 ? values[beside->back[s] * PROBE_BYTES + v] : 0;
        near += beside->open >> s & 1;
    }
    look->from = near ? (2 * sum + near) / (2 * near) : v ? values[v - 1] : 0;
    size_t count = 0;
    for (int s = 0; s < SIDES; s++) {
        look->taps[count++] = beside->open >> s & 1 ? values[beside->back[s] * PROBE_BYTES + v] - look->from : 0;
    }
    int k = v % 3, inside = v % (VALUES / 2);
    look->taps[count++] = k ? kept->above[v - 1] : 0;
    look->taps[count++] = k > 1 ? kept->above[v - 2] : 0;
    for (int back = 3; back < VALUES / 2; back += 3) {
        look->taps[count++] = inside >= back ? kept->above[v - back] : 0;
    }
    look->tap_count = count;
    ask(look, guess);
    int rest = look->lean - 16 * (look->base - look->from), before = k ? abs(missed[v - 1]) : 0, face = v >= 3 ? abs(missed[v - 3]) : 0;
    look->cases[0] = v * 12 + code_grade(spread);
    look->cases[1] = (v * 12 + code_grade(around)) * 5 + code_step(before);
    look->cases[2] = (v * 9 + code_side(look->from - look->base)) * 5 + (rest < -4 ? 0 : rest < -1 ? 1 : rest < 2 ? 2 : rest < 5 ? 3 : 4);
    look->cases[3] = ((v / 3 * 9 + code_side(k ? kept->above[v - 1] : 0)) * 9 + code_side(k > 1 ? kept->above[v - 2] : 0)) * 9 +
                     code_side(v >= 3 ? kept->above[v - 3] : 0);
    look->cases[4] = v * 32 + look->base / 8;
    look->cases[5] = (code_grade(kept->recent / 4) * 12 + code_grade(around)) * 12 + code_grade(face + before);
    look->mix = v;
}

static void write_air(Coder *coder, const uint8_t *probes, const size_t count[static 3])
{
    CodeModel marks = code_model(MARK_CASES, COUNT(MARK_CASES), 1, AIR_MOST), model = code_model(AIR_CASES, COUNT(AIR_CASES), VALUES, AIR_MOST);
    size_t all = count[0] * count[1] * count[2];
    int16_t *missed = mem(all, VALUES * sizeof *missed);
    Guess *guesses = mem(VALUES, sizeof *guesses);
    for (size_t i = 0; i < (size_t)3 * VALUES; i++) {
        guesses[i / 3].weights[i % 3] = 65536 / 3;
    }
    Look look = {0};
    for (size_t i = 0; i < all; i++) {
        const uint8_t *probe = probes + i * PROBE_BYTES;
        Beside beside = beside_of(probe, i, count);
        code_bit(coder, &marks, (const int[]){beside.open, beside.far}, 0, 0, *probe);
        Kept kept = {0};
        for (int v = 0; *probe && v < VALUES; v++) {
            int16_t *mine = missed + i * VALUES;
            look_at_air(&look, &guesses[v], probe + 1, mine, &beside, &kept, v);
            mine[v] = (int16_t)(probe[1 + v] - look.base);
            code_number(coder, &model, look.cases, look.mix, mine[v]);
            guess_learn(&guesses[v], look.taps, look.tap_count, 16 * (probe[1 + v] - look.from) - look.lean, AIR_HASTE);
            kept.above[v] = probe[1 + v] - look.from;
            kept.recent += 4 * abs(mine[v]) - kept.recent / 4;
        }
    }
}

static void write_air_change(Coder *coder, CodeModel *changed, CodeModel *change, const uint8_t *before, const uint8_t *now, const size_t count[static 3])
{
    size_t row = count[0], layer = count[0] * count[1], all = layer * count[2];
    bool *differs = mem(all, sizeof *differs);
    for (size_t i = 0; i < all; i++) {
        int beside = (i % row && differs[i - 1]) | (i % layer >= row && differs[i - row]) << 1 | (i >= layer && differs[i - layer]) << 2;
        size_t at = i * PROBE_BYTES;
        differs[i] = memcmp(before + at, now + at, PROBE_BYTES) != 0;
        code_bit(coder, changed, &beside, 0, 0, differs[i]);
        if (differs[i]) {
            write_change(coder, change, before + at, now + at, PROBE_BYTES);
        }
    }
}

/* --- the files --- */

static void put_double(Buffer *out, double value)
{
    uint64_t bits;
    memcpy(&bits, &value, sizeof bits);
    put_le32(out, (uint32_t)bits);
    put_le32(out, (uint32_t)(bits >> 32U));
}

static void put_stream(Buffer *out, Coder *coder)
{
    Bytes stream = coder_close(coder);
    put_le32(out, (uint32_t)stream.size);
    put_bytes(out, stream);
}

Bytes light_tiles_file(const TilesInput *input)
{
    Buffer out = {0}, sizes = {0};
    size_t texels = 0;
    for (size_t i = 0; i < 2 * input->wall_count; i++) {
        put_le32(&sizes, (uint32_t)input->walls[i / 2][i % 2]);
        texels += i % 2 ? (size_t)input->walls[i / 2][0] * (size_t)input->walls[i / 2][1] : 0;
    }
    put_text(&out, "MTLT");
    put_le32(&out, 1);
    put_double(&out, input->density);
    put_double(&out, input->ceiling);
    put_le32(&out, (uint32_t)input->height);
    put_le32(&out, crc32_add(0, bytes_of(&sizes)));
    put_u8(&out, (unsigned)input->lamp_count);
    for (size_t i = 0; i < input->lamp_count; i++) {
        size_t length = strlen(input->lamps[i].name);
        NEED(length && length <= LONGEST && input->lamps[i].channel >= 0 && input->lamps[i].channel < CHANNELS, "the lamp %s does not fit the light file",
             input->lamps[i].name);
        put_u8(&out, (unsigned)length);
        put_text(&out, input->lamps[i].name);
        put_u8(&out, (unsigned)input->lamps[i].channel);
    }
    put_u8(&out, (unsigned)input->build_count);
    WallWriter *writer = mem(1, sizeof *writer);
    writer->coder = coder_open();
    writer->colour = code_model(COLOUR_CASES, COUNT(COLOUR_CASES), (size_t)COLOURS * 6, COLOUR_MOST);
    writer->open = code_model(OPEN_CASES, COUNT(OPEN_CASES), 3, COLOUR_MOST);
    writer->any = code_model(ANY_CASES, 1, 1, COLOUR_MOST);
    writer->changed = code_model(CHANGED_CASES, 1, 1, AIR_MOST);
    writer->change = code_model(CHANGE_CASES, COUNT(CHANGE_CASES), 1, COLOUR_MOST);
    for (size_t c = 0; c < COLOURS; c++) {
        static const int32_t first[] = {49152, 49152, -32768};
        memcpy(writer->guesses[c].weights, first, sizeof first);
        writer->guesses[c].weights[6] = c ? 65536 : 0;
    }
    int16_t *missed = mem(texels, TEXEL_BYTES * sizeof *missed);
    for (size_t b = 0; b < input->build_count; b++) {
        const TilesBuild *build = &input->builds[b];
        NEED(strlen(build->source) == DIGEST, "the build of the level has no sha256");
        put_text(&out, build->source);
        put_double(&out, build->exposure);
        put_double(&out, build->scale);
        put_le32(&out, crc32_add(0, (Bytes){build->texels, texels * TEXEL_BYTES}));
        for (size_t w = 0, at = 0; w < input->wall_count; w++) {
            const int *size = input->walls[w];
            if (b) {
                write_wall_change(writer, input->builds[0].texels + at, build->texels + at, size);
            } else {
                write_wall(writer, build->texels + at, missed + at, size);
            }
            at += (size_t)size[0] * (size_t)size[1] * TEXEL_BYTES;
        }
    }
    put_stream(&out, &writer->coder);
    return bytes_of(&out);
}

Bytes light_air_file(const TilesInput *input)
{
    enum { COUNTS = 24 }; /* where the counts stand in the head */
    Buffer out = {0};
    Coder coder = coder_open();
    CodeModel changed = code_model(CHANGED_CASES, 1, 1, AIR_MOST), change = code_model(AIR_CHANGE_CASES, COUNT(AIR_CHANGE_CASES), 1, COLOUR_MOST);
    Bytes first = input->builds[0].air;
    const size_t count[3] = {le32(first, COUNTS), le32(first, COUNTS + 4), le32(first, COUNTS + 8)};
    size_t size = count[0] * count[1] * count[2] * PROBE_BYTES;
    put_text(&out, "MTLA");
    put_le32(&out, 1);
    put_u8(&out, (unsigned)input->build_count);
    for (size_t b = 0; b < input->build_count; b++) {
        Bytes air = input->builds[b].air;
        NEED(air.size == AIR_HEAD + size && !memcmp(air.data + COUNTS, first.data + COUNTS, 12), "two builds of the level have another grid of air");
        put(&out, air.data, AIR_HEAD);
        put_le32(&out, crc32_add(0, (Bytes){air.data + AIR_HEAD, size}));
        if (b) {
            write_air_change(&coder, &changed, &change, first.data + AIR_HEAD, air.data + AIR_HEAD, count);
        } else {
            write_air(&coder, air.data + AIR_HEAD, count);
        }
    }
    put_stream(&out, &coder);
    return bytes_of(&out);
}
