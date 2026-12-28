#include "core/light_tiles.h"

#include <math.h>
#include <stdlib.h>

#include "core/light_look.h"
#include "shimmy/payload.h"

enum {
    SIDE = 16,          /* texels along the longest side of a block */
    RUN = 14,           /* a number up to here is that many ones */
    NUMBER = RUN + 24,  /* the bits that know how large a number mostly is */
    PLANES = 4,         /* the brightness stands last, and is written first */
    BRIGHT = PLANES - 1,
    GRADES = 12,        /* how much the texels around one differ */
    CHANNELS = 4,
    FILLS = 6,          /* rounds that look for the cheapest values of the texels that nothing shows */
};
static const double PI = 3.14159265358979323846;
static const double SHOWN = 1.42;     /* texels from a triangle up to which the renderer may blend a texel into it */
static const double LEAST_OLD = 0.02; /* a wall that the cartridge left darker counts as this bright */
static const double DIMMEST = 1e-6;   /* the least scale of the light */
static const double ROUNDED = 0.36;   /* what is added to a wave before it is cut to a whole number: a small one becomes none */
static const double WIDER[PLANES] = {1.6, 1.2, 1.6, 1}; /* the step of each plane. The eye sees green best */

/* --- the coder --- */

/* The chance of a zero, as the mean of an estimate that learns fast and one that learns slowly. */
typedef struct {
    uint16_t fast, slow;
} Bit;

typedef struct {
    Buffer out;
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    size_t held;
} Coder;

static void bits_open(Bit *bits, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        bits[i] = (Bit){32768, 32768};
    }
}

static void coder_shift(Coder *coder)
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

static void code(Coder *coder, Bit *bit, bool value)
{
    uint32_t chance = ((uint32_t)bit->fast + bit->slow) >> 1U;
    chance = chance < 64 ? 64 : chance > 65472 ? 65472 : chance;
    uint32_t bound = (coder->range >> 16U) * chance;
    if (value) {
        coder->low += bound;
        coder->range -= bound;
        bit->fast = (uint16_t)(bit->fast - (bit->fast >> 4U));
        bit->slow = (uint16_t)(bit->slow - (bit->slow >> 7U));
    } else {
        coder->range = bound;
        bit->fast = (uint16_t)(bit->fast + ((65535U - bit->fast) >> 4U));
        bit->slow = (uint16_t)(bit->slow + ((65535U - bit->slow) >> 7U));
    }
    while (coder->range < 1U << 24U) {
        coder->range <<= 8U;
        coder_shift(coder);
    }
}

static void code_even(Coder *coder, bool value)
{
    Bit even = {32768, 32768};
    code(coder, &even, value);
}

/* A whole number: up to RUN ones, and the rest as its count of bits and those. */
static void code_number(Coder *coder, Bit bits[static NUMBER], unsigned value)
{
    for (unsigned i = 0; i < RUN; i++) {
        code(coder, &bits[i], value > i);
        if (value <= i) {
            return;
        }
    }
    unsigned rest = value - RUN + 1, wide = 0;
    while (rest >> (wide + 1)) {
        wide++;
    }
    for (unsigned i = 0; i <= wide; i++) {
        code(coder, &bits[RUN + i], i < wide);
    }
    for (unsigned i = wide; i-- > 0;) {
        code_even(coder, rest >> i & 1U);
    }
}

/* --- the waves --- */

typedef struct {
    Bit empty[3], last[3][NUMBER], size[4][7][NUMBER], sign;
} WaveBits;

typedef struct {
    int place;
    double key;
} Rank;

typedef struct {
    Coder coder;
    WaveBits bits[PLANES];
    double waves[SIDE + 1][SIDE][SIDE];
    double before[PLANES]; /* the mean of the block before */
    int emptied[PLANES];   /* how many blocks before were empty, up to 2 */
} Writer;

typedef struct {
    double *values;
    const bool *shown;
    int wide, high;
} Plane;

static int by_rank(const void *a, const void *b)
{
    const Rank *x = a, *y = b;
    return x->key != y->key ? (x->key < y->key ? -1 : 1) : x->place - y->place;
}

/* The waves of a block, the longest first. */
static void scan_of(int wide, int high, int out[static SIDE * SIDE])
{
    Rank ranks[SIDE * SIDE];
    for (int i = 0; i < wide * high; i++) {
        ranks[i] = (Rank){i, (double)(i % wide * high + i / wide * wide)};
    }
    qsort(ranks, (size_t)(wide * high), sizeof *ranks, by_rank);
    for (int i = 0; i < wide * high; i++) {
        out[i] = ranks[i].place;
    }
}

static void waves_open(double waves[SIDE + 1][SIDE][SIDE])
{
    for (int n = 1; n <= SIDE; n++) {
        for (int u = 0; u < n; u++) {
            for (int x = 0; x < n; x++) {
                waves[n][u][x] = sqrt((u ? 2.0 : 1.0) / n) * cos(PI * (x + 0.5) * u / n);
            }
        }
    }
}

/* Turns the texels of a block into waves, or back. */
static void turn(double (*waves)[SIDE][SIDE], const double *in, double *out, int wide, int high, bool back)
{
    double half[SIDE * SIDE];
    for (int i = 0; i < wide * high; i++) {
        int u = i % wide, y = i / wide;
        half[i] = 0;
        for (int x = 0; x < wide; x++) {
            half[i] += in[y * wide + x] * (back ? waves[wide][x][u] : waves[wide][u][x]);
        }
    }
    for (int i = 0; i < wide * high; i++) {
        int u = i % wide, v = i / wide;
        out[i] = 0;
        for (int y = 0; y < high; y++) {
            out[i] += half[y * wide + u] * (back ? waves[high][y][v] : waves[high][v][y]);
        }
    }
}

/* How large the waves are that lie next to one and are written already. */
static int busy_of(const int *levels, int x, int y, int wide, int high)
{
    const int *at = levels + y * wide + x;
    int near = x + 1 < wide ? 2 * abs(at[1]) : 0;
    near += y + 1 < high ? 2 * abs(at[wide]) : 0;
    near += x + 1 < wide && y + 1 < high ? abs(at[wide + 1]) : 0;
    near += x + 2 < wide ? abs(at[2]) : 0;
    near += y + 2 < high ? abs(at[2 * wide]) : 0;
    return near > 11 ? 6 : near > 7 ? 5 : near > 4 ? 4 : near > 2 ? 3 : near;
}

static void write_waves(Writer *writer, int plane, const int *levels, int wide, int high)
{
    WaveBits *bits = &writer->bits[plane];
    Coder *coder = &writer->coder;
    int scan[SIDE * SIDE], count = wide * high, last = count;
    scan_of(wide, high, scan);
    while (last && !levels[scan[last - 1]]) {
        last--;
    }
    int *emptied = &writer->emptied[plane];
    code(coder, &bits->empty[*emptied], !last);
    *emptied = last ? 0 : *emptied < 2 ? *emptied + 1 : 2;
    if (!last) {
        return;
    }
    Bit *place = bits->last[count <= 16 ? 0 : count <= 64 ? 1 : 2];
    unsigned bucket = 0;
    while ((unsigned)last >> (bucket + 1)) {
        bucket++;
    }
    code_number(coder, place, bucket);
    for (unsigned i = bucket; i-- > 0;) {
        code(coder, &place[RUN + 2 + bucket], (unsigned)last >> i & 1U);
    }
    for (int s = last; s-- > 0;) {
        int i = scan[s], x = i % wide, y = i / wide, band = x + y == 0 ? 0 : x + y < 3 ? 1 : x + y < 7 ? 2 : 3;
        /* The last one is never none, so it counts from one. */
        code_number(coder, bits->size[band][busy_of(levels, x, y, wide, high)], (unsigned)abs(levels[i]) - (s == last - 1));
        if (levels[i] && band) {
            code_even(coder, levels[i] < 0);
        } else if (levels[i]) {
            code(coder, &bits->sign, levels[i] < 0);
        }
    }
}

/* Writes one block of a plane and puts in its place what the reader gets. */
static void write_block(Writer *writer, int number, const Plane *plane, const int corner[static 2], const int size[static 2], double step)
{
    double want[SIDE * SIDE], waves[SIDE * SIDE], made[SIDE * SIDE], mean = 0, zero = writer->before[number] * sqrt(size[0] * size[1]);
    int levels[SIDE * SIDE] = {0}, count = size[0] * size[1], shown = 0, at[SIDE * SIDE];
    for (int i = 0; i < count; i++) {
        at[i] = (corner[1] + i / size[0]) * plane->wide + corner[0] + i % size[0];
        want[i] = plane->values[at[i]];
        mean += plane->shown[at[i]] ? want[i] : 0;
        shown += plane->shown[at[i]];
        made[i] = 0;
    }
    mean = shown ? mean / shown : writer->before[number];
    for (int round = 0; round < (shown < count ? FILLS : 1); round++) {
        for (int i = 0; i < count; i++) {
            want[i] = plane->shown[at[i]] ? want[i] : round ? made[i] : mean;
        }
        turn(writer->waves, want, waves, size[0], size[1], false);
        waves[0] -= zero;
        for (int i = 0; i < count; i++) {
            int whole = (int)(fabs(waves[i]) / step + (i ? ROUNDED : 0.5));
            levels[i] = waves[i] < 0 ? -whole : whole;
            waves[i] = levels[i] * step;
        }
        waves[0] += zero;
        turn(writer->waves, waves, made, size[0], size[1], true);
    }
    write_waves(writer, number, levels, size[0], size[1]);
    for (int i = 0; i < count; i++) {
        plane->values[at[i]] = made[i];
    }
    writer->before[number] = waves[0] / sqrt(count);
}

static void write_plane(Writer *writer, int number, const Plane *plane, double step)
{
    int columns = (plane->wide + SIDE - 1) / SIDE, rows = (plane->high + SIDE - 1) / SIDE;
    for (int i = 0; i < rows * columns; i++) {
        int c = i % columns, r = i / columns;
        int left = c * plane->wide / columns, top = r * plane->high / rows;
        write_block(writer, number, plane, (const int[2]){left, top},
                    (const int[2]){(c + 1) * plane->wide / columns - left, (r + 1) * plane->high / rows - top}, step);
    }
}

/* --- the walls --- */

/* The square root of the light that the cartridge gave a texel. */
static Vec old_root(const TilesInput *input, const Chart *chart, int x, int y)
{
    double weights[3];
    int face = chart_member(chart, x, y, weights);
    const Vec *albedo = &input->lit->scene->materials[input->lit->scene->faces.items[face].material].albedo;
    Vec out;
    for (int k = 0; k < 3; k++) {
        const Vec *corner = input->old[face].corner;
        double vertex = weights[0] * corner[0].v[k] + weights[1] * corner[1].v[k] + weights[2] * corner[2].v[k];
        out.v[k] = sqrt(fmax(0, look_brings_back(vertex, albedo->v[k])));
    }
    return out;
}

/* How far a place of a chart lies from a triangle, in texels. */
static double apart(double u, double v, const Point p[static 3])
{
    double best = INFINITY, area = (p[1].u - p[0].u) * (p[2].v - p[0].v) - (p[2].u - p[0].u) * (p[1].v - p[0].v);
    if (area != 0) {
        double second = ((u - p[0].u) * (p[2].v - p[0].v) - (p[2].u - p[0].u) * (v - p[0].v)) / area;
        double third = ((p[1].u - p[0].u) * (v - p[0].v) - (u - p[0].u) * (p[1].v - p[0].v)) / area;
        if (second >= 0 && third >= 0 && second + third <= 1) {
            return 0;
        }
    }
    for (int i = 0; i < 3; i++) {
        Point a = p[i], b = p[(i + 1) % 3];
        double x = b.u - a.u, y = b.v - a.v, length = x * x + y * y;
        double part = length != 0 ? fmin(fmax(((u - a.u) * x + (v - a.v) * y) / length, 0), 1) : 0;
        best = fmin(best, hypot(a.u + x * part - u, a.v + y * part - v));
    }
    return best;
}

/* Which texels of a chart a triangle can show. */
static bool *shown_of(const Charts *charts, const Chart *chart)
{
    bool *out = mem(chart_size(chart), sizeof *out);
    for (size_t i = 0; i < chart_size(chart); i++) {
        double x = (double)(i % (size_t)chart->size[0]), y = (double)(i / (size_t)chart->size[0]);
        for (size_t m = 0; m < chart->members.count && !out[i]; m++) {
            out[i] = apart(x, y, charts->where[chart->members.items[m]]) < SHOWN;
        }
    }
    return out;
}

static void write_wall(Writer *writer, const TilesInput *input, const Chart *chart, const bool *shown, double scale, double step)
{
    size_t size = chart_size(chart);
    MemMark mark = mem_mark();
    Vec *old = mem(size, sizeof *old), *want = mem(size, sizeof *want);
    Plane plane = {.values = mem(size, sizeof(double)), .shown = shown, .wide = chart->size[0], .high = chart->size[1]};
    double *bright = mem(size, sizeof *bright), sum = 0;
    for (size_t i = 0; i < size; i++) {
        int x = (int)i % chart->size[0], y = (int)i / chart->size[0];
        old[i] = old_root(input, chart, x, y);
        sum += vec_dot(old[i], old[i]);
        for (size_t k = 0; k < 3; k++) {
            want[i].v[k] = 255 * sqrt(fmin(1, fmax(0, input->layers->parts[PART_LAMPS][3 * chart_texel(chart, x, y) + k]) / scale));
        }
    }
    double whole = fmax(LEAST_OLD, sqrt(sum / (3 * (double)size)));
    for (size_t i = 0; i < size; i++) {
        old[i] = vec_scaled(old[i], 1 / whole);
        plane.values[i] = fmin(1000, vec_dot(want[i], old[i]) / (vec_dot(old[i], old[i]) + DIMMEST));
    }
    write_plane(writer, BRIGHT, &plane, step * WIDER[BRIGHT]);
    memcpy(bright, plane.values, size * sizeof *bright);
    for (int k = 0; k < BRIGHT; k++) {
        for (size_t i = 0; i < size; i++) {
            plane.values[i] = want[i].v[k] - bright[i] * old[i].v[k];
        }
        write_plane(writer, k, &plane, step * WIDER[k]);
    }
    /* The bytes of the coder were made since the mark too. */
    Bytes kept = mem_free_but(mark, bytes_of(&writer->coder.out));
    Buffer again = {0};
    put_bytes(&again, kept);
    writer->coder.out = again;
}

/* --- what the walls hold off --- */

typedef struct {
    Bit any, size[GRADES][NUMBER], sign;
} OpenBits;

/* What a texel most likely holds, by those before it: the edge that runs through them, or their slope. */
static int guess(int west, int north, int corner)
{
    int low = west < north ? west : north, high = west < north ? north : west;
    return corner >= high ? low : corner <= low ? high : west + north - corner;
}

static int grade_of(int busy)
{
    static const int marks[GRADES - 1] = {0, 1, 2, 4, 6, 9, 14, 22, 36, 60, 110};
    int out = 0;
    while (out < GRADES - 1 && busy > marks[out]) {
        out++;
    }
    return out;
}

static void write_open(Coder *coder, OpenBits *bits, uint8_t *values, const bool *shown, int wide, int high)
{
    bool lit = false;
    for (int i = 0; i < wide * high; i++) {
        lit = lit || (shown[i] && values[i]);
    }
    code(coder, &bits->any, lit);
    for (int i = 0; lit && i < wide * high; i++) {
        int x = i % wide, y = i / wide;
        int west = x ? values[i - 1] : y ? values[i - wide] : 0, north = y ? values[i - wide] : west;
        int corner = x && y ? values[i - wide - 1] : north, east = y && x + 1 < wide ? values[i - wide + 1] : north;
        int from = guess(west, north, corner), miss = shown[i] ? values[i] - from : 0;
        code_number(coder, bits->size[grade_of(abs(west - corner) + abs(north - corner) + abs(east - north))], (unsigned)abs(miss));
        if (miss) {
            code(coder, &bits->sign, miss < 0);
        }
        values[i] = (uint8_t)(from + miss);
    }
}

/* The visibility of one channel of a wall. Lights of one channel never reach the same texel. */
static void open_of(const TilesInput *input, const Chart *chart, int channel, uint8_t *out)
{
    memset(out, 0, chart_size(chart));
    for (size_t n = 0; n < input->layers->named_count; n++) {
        for (size_t i = 0; input->channels[n] == channel && i < chart_size(chart); i++) {
            float open = input->layers->named[n].open[chart_texel(chart, (int)i % chart->size[0], (int)i / chart->size[0])];
            out[i] = open != 0 ? (uint8_t)(255 * (double)open + 0.5) : out[i];
        }
    }
}

/* --- the file --- */

static void put_probe(Buffer *out, const Air *air)
{
    Vec sums[2 * FACES] = {0};
    size_t count = 0;
    for (size_t i = 0; i < air->probe_count; i++) {
        const Probe *probe = &air->probes[i];
        for (size_t f = 0; probe->valid && f < FACES; f++) {
            sums[f] = vec_add(sums[f], probe->sky[f]);
            sums[FACES + f] = vec_add(sums[FACES + f], probe->bounce[f]);
        }
        count += probe->valid;
    }
    for (size_t i = 0; i < (size_t)6 * FACES; i++) {
        put_f32(out, sums[i / 3].v[i % 3] / (double)count);
    }
}

Bytes light_tiles_file(const TilesInput *input)
{
    const Charts *charts = &input->lit->charts;
    const Layers *layers = input->layers;
    double scale = DIMMEST;
    Buffer out = {0}, sizes = {0};
    for (size_t i = 0; i < 3 * LIGHT_WIDTH * layers->height; i++) {
        scale = fmax(scale, layers->parts[PART_LAMPS][i]);
        NEED(layers->parts[PART_SKY][i] == 0 && layers->parts[PART_BOUNCE][i] == 0, "the level holds light beside its lamps, and tiles have no place for it");
    }
    double step = input->quality / sqrt(input->exposure * scale);
    Writer *writer = mem(1, sizeof *writer);
    OpenBits *open = mem(CHANNELS, sizeof *open);
    bits_open((Bit *)writer->bits, sizeof writer->bits / (sizeof(Bit)));
    bits_open((Bit *)open, CHANNELS * sizeof *open / (sizeof(Bit)));
    waves_open(writer->waves);
    writer->coder = (Coder){.range = UINT32_MAX, .held = 1};
    const bool **shown = mem(charts->count, sizeof *shown);
    for (size_t c = 0; c < charts->count; c++) {
        shown[c] = shown_of(charts, &charts->items[c]);
        put_le32(&sizes, (uint32_t)charts->items[c].size[0]);
        put_le32(&sizes, (uint32_t)charts->items[c].size[1]);
    }
    for (size_t c = 0; c < charts->count; c++) {
        write_wall(writer, input, &charts->items[c], shown[c], scale, step);
    }
    for (size_t i = 0; i < CHANNELS * charts->count; i++) {
        const Chart *chart = &charts->items[i / CHANNELS];
        uint8_t *values = mem(chart_size(chart), 1);
        open_of(input, chart, (int)(i % CHANNELS), values);
        write_open(&writer->coder, &open[i % CHANNELS], values, shown[i / CHANNELS], chart->size[0], chart->size[1]);
    }
    for (int i = 0; i < 5; i++) {
        coder_shift(&writer->coder);
    }
    put_text(&out, "MTLT");
    put_le32(&out, 1);
    NEED(strlen(input->source) == 64, "the build of the level has no sha256");
    put_text(&out, input->source);
    const double numbers[] = {input->lit->profile->density, input->exposure, input->lit->profile->ceiling, scale, step};
    for (size_t i = 0; i < COUNT(numbers); i++) {
        put_f32(&out, numbers[i]);
    }
    put_le32(&out, shimmy_crc32(0, sizes.data, sizes.size));
    put_probe(&out, input->air);
    put_u8(&out, (unsigned)layers->named_count);
    for (size_t i = 0; i < layers->named_count; i++) {
        NEED(strlen(layers->named[i].name) < 64, "the name of a lamp is too long");
        put_u8(&out, (unsigned)strlen(layers->named[i].name));
        put_text(&out, layers->named[i].name);
        put_u8(&out, (unsigned)input->channels[i]);
    }
    put_le32(&out, (uint32_t)writer->coder.out.size);
    put_bytes(&out, bytes_of(&writer->coder.out));
    return bytes_of(&out);
}
