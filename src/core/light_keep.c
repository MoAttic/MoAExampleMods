#include "core/light_keep.h"

#include <math.h>
#include <stdlib.h>

#include "core/light_look.h"
#include "core/number.h"
#include "core/parallel.h"

static const double DARK = 1e-4; /* a stored value under which the old light counts as none */
static const double LIT = 0.25;  /* the stored brightness that a wall showed in the old light from which a shadow may go as deep as it wants */
static const double ROOM = 5, SHARE = 0.5; /* metres over which a room is measured, and how much of its old brightness it shows at least */
static const double SPOT = 2.5, LEAST = 0.56; /* the same for a single tile. A little over a half, since the level gives some light back */
static const double DOWN = -0.5; /* a surface whose normal points lower is a ceiling, or the bottom of a bridge */
enum { ROUNDS = 18, SIDES = 3, SPAN = 1024 }; /* halvings that find the strength of the rays, sides of a room, and texels of one work */

/* What a texel shows and showed. */
typedef struct {
    Vec was;                                 /* the light that shows what the old game showed */
    const Vec *albedo;                       /* the paint */
    double bright, stored, painted, showed;  /* its brightness, linear and stored, without the paint and with it */
    Vec rays, drawn;                         /* the light of the bake, and the part that the game draws itself */
    Vec at;
    double up; /* how far its surface looks up, from 1 to -1 */
    double gain, cover;
    bool here, still, known; /* on a chart, of what lies round the level, and whether its cover is known */
} Mark;

typedef struct {
    const Lit *lit;
    const Layers *layers;
    const OldLight *old;
    Mark *marks;
    size_t texels;
    double exposure, strength;
    size_t *samples; /* those of a wall of the level */
    double *weights, *values;
    size_t sample_count;
    const char *const *far;
    size_t far_count;
    Rooms rooms;
    bool tiles; /* whether the rooms are single tiles */
} Keep;

double keep_held(double ratio, double least, double most)
{
    if (ratio <= 0) {
        return least;
    }
    double way = log(ratio), room = way > 0 ? log(most) : -log(least);
    return exp(room * tanh(way / room));
}

double keep_depth(double old, const Keeping *keeping)
{
    return keeping->dark + (keeping->least - keeping->dark) * fmin(1, old / LIT);
}

/* The corner of the grid before a place, and how far the place lies past it. */
static void cell_of(Vec at, double step, long low[static 3], double part[static 3])
{
    for (int k = 0; k < 3; k++) {
        low[k] = (long)floor(at.v[k] / step);
        part[k] = at.v[k] / step - (double)low[k];
    }
}

/* One of the eight corners of the cell round a place, with its share, or NULL for one outside of the grid. */
static double *corner_of(const Rooms *rooms, const long low[static 3], const double part[static 3], int side, unsigned number, double *share)
{
    size_t index = 0;
    *share = 1;
    for (int k = 0; k < 3; k++) {
        int far = (int)(number >> (unsigned)k & 1U);
        long at = low[k] + far - rooms->low[k];
        if (at < 0 || at >= rooms->count[k]) {
            return nullptr;
        }
        index = index * (size_t)rooms->count[k] + (size_t)at;
        *share *= far ? part[k] : 1 - part[k];
    }
    return rooms->sums[SIDES * index + (size_t)side];
}

Rooms rooms_measure(const RoomPlace *places, size_t count, double step, double least)
{
    Rooms out = {.step = step, .least = least};
    long high[3] = {0}, low[3];
    double part[3], share;
    size_t size = SIDES;
    for (size_t i = 0; i < count; i++) {
        cell_of(places[i].at, step, low, part);
        for (int k = 0; k < 3; k++) {
            out.low[k] = !i || low[k] < out.low[k] ? low[k] : out.low[k];
            high[k] = !i || low[k] + 1 > high[k] ? low[k] + 1 : high[k];
        }
    }
    for (int k = 0; k < 3; k++) {
        out.count[k] = high[k] - out.low[k] + 1;
        size *= (size_t)out.count[k];
    }
    out.sums = mem(size, sizeof *out.sums);
    for (size_t i = 0; i < count; i++) {
        cell_of(places[i].at, step, low, part);
        for (unsigned n = 0; n < 8; n++) {
            double *sums = corner_of(&out, low, part, places[i].side, n, &share);
            sums[0] += places[i].weight * share * places[i].now;
            sums[1] += places[i].weight * share * places[i].was;
        }
    }
    return out;
}

double rooms_gain(const Rooms *rooms, Vec at, int side)
{
    long low[3];
    double part[3], share, ours = 0, theirs = 0;
    cell_of(at, rooms->step, low, part);
    for (unsigned n = 0; n < 8; n++) {
        const double *sums = corner_of(rooms, low, part, side, n, &share);
        if (sums) {
            ours += sums[0] * share;
            theirs += sums[1] * share;
        }
    }
    return ours > 0 ? fmax(1, rooms->least * theirs / ours) : 1;
}

/* The corners of a face in a fixed order, in hundredths of a metre. */
typedef struct {
    double key[9];
    size_t face;
} Shape;

static int by_shape(const void *a, const void *b)
{
    const Shape *x = a, *y = b;
    for (int k = 0; k < 9; k++) {
        if (x->key[k] != y->key[k]) {
            return x->key[k] < y->key[k] ? -1 : 1;
        }
    }
    return 0;
}

static int by_point(const void *a, const void *b)
{
    const double *x = a, *y = b;
    for (int k = 0; k < 3; k++) {
        if (x[k] != y[k]) {
            return x[k] < y[k] ? -1 : 1;
        }
    }
    return 0;
}

static Shape shape_of(const Charts *charts, size_t face)
{
    Shape out = {.face = face};
    for (size_t k = 0; k < 9; k++) {
        out.key[k] = rounded(charts->faces->items[face].corner[k / 3].v[k % 3], 2);
    }
    qsort(out.key, 3, 3 * sizeof *out.key, by_point);
    return out;
}

/* The face that looks up in the place of a face, or SIZE_MAX. */
static size_t upper_face(const Charts *charts, const Shape *shapes, size_t count, size_t face)
{
    Shape wanted = shape_of(charts, face);
    const Shape *found = count ? bsearch(&wanted, shapes, count, sizeof *shapes, by_shape) : nullptr;
    return found ? found->face : SIZE_MAX;
}

static int texel_near(double value, int size)
{
    int at = (int)(value + 0.5);
    return at < 0 ? 0 : at > size - 1 ? size - 1 : at;
}

size_t *keep_sheets(const Charts *charts)
{
    size_t *out = mem(LIGHT_WIDTH * charts->height, sizeof *out), count = 0;
    memset(out, 0xFF, LIGHT_WIDTH * charts->height * sizeof *out);
    Shape *shapes = mem(charts->faces->count, sizeof *shapes);
    for (size_t i = 0; i < charts->faces->count; i++) {
        if (charts->items[charts->of[i]].normal.v[1] > -DOWN) {
            shapes[count++] = shape_of(charts, i);
        }
    }
    qsort(shapes, count, sizeof *shapes, by_shape);
    for (size_t c = 0; c < charts->count; c++) {
        const Chart *chart = &charts->items[c];
        size_t above = SIZE_MAX;
        bool whole_sheet = chart->normal.v[1] < DOWN;
        for (size_t i = chart->members.count; whole_sheet && i-- > 0;) {
            above = upper_face(charts, shapes, count, (size_t)chart->members.items[i]);
            whole_sheet = above != SIZE_MAX;
        }
        for (int i = 0; whole_sheet && i < chart->size[0] * chart->size[1]; i++) {
            const Chart *upper = &charts->items[charts->of[above]];
            Vec at = chart_plane(charts, chart, i % chart->size[0], i / chart->size[0]);
            int x = texel_near((vec_dot(at, upper->axes[0]) - upper->low[0]) * upper->scale[0], upper->size[0]);
            int y = texel_near((vec_dot(at, upper->axes[1]) - upper->low[1]) * upper->scale[1], upper->size[1]);
            out[chart_texel(chart, i % chart->size[0], i / chart->size[0])] = chart_texel(upper, x, y);
        }
    }
    return out;
}

static Vec each_times(Vec a, Vec b) { return (Vec){{a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2]}}; }

/* Notes the old light, the paint and the place of each texel of a chart. */
static void mark_chart(void *context, size_t number)
{
    Keep *keep = context;
    const Lit *lit = keep->lit;
    const Chart *chart = &lit->charts.items[number];
    const Material *paint = &lit->scene->materials[lit->scene->faces.items[chart->members.items[0]].material];
    bool still = false;
    for (size_t i = 0; i < chart->members.count; i++) {
        paint = &lit->scene->materials[lit->scene->faces.items[chart->members.items[i]].material];
        still = still || (paint->image && text_index(keep->far, keep->far_count, paint->image) >= 0);
    }
    for (int i = 0; i < chart->size[0] * chart->size[1]; i++) {
        int x = i % chart->size[0], y = i / chart->size[0];
        double weights[3];
        const OldLight *old = &keep->old[chart_member(chart, x, y, weights)];
        Mark *mark = &keep->marks[chart_texel(chart, x, y)];
        mark->here = true;
        mark->still = still;
        mark->gain = 1;
        mark->albedo = &paint->albedo;
        mark->at = chart_plane(&lit->charts, chart, x, y);
        mark->up = chart->normal.v[1];
        for (int k = 0; k < 3; k++) {
            double vertex = weights[0] * old->corner[0].v[k] + weights[1] * old->corner[1].v[k] + weights[2] * old->corner[2].v[k];
            mark->was.v[k] = look_brings_back(vertex, mark->albedo->v[k]);
        }
        mark->bright = look_luma(mark->was);
        mark->stored = look_encoded(fmin(1, mark->bright));
        mark->painted = look_luma(each_times(mark->was, paint->albedo));
        mark->showed = look_encoded(fmin(1, mark->painted));
    }
}

/* What shows on a texel at a strength of the rays, already exposed. */
static Vec whole_light(const Keep *keep, const Mark *mark, double strength)
{
    const Keeping *keeping = &keep->lit->profile->keeping;
    if (mark->still) {
        return mark->was;
    }
    if (mark->stored < DARK || mark->showed < DARK) {
        return vec_scaled(mark->drawn, keep->exposure);
    }
    double ours = look_encoded(fmin(1, mark->painted * strength * look_luma(mark->rays) / mark->bright));
    double share = keep_held(ours / mark->showed, keep_depth(mark->showed, keeping), keeping->most);
    share = share < 1 ? fmin(1, share * mark->gain) : share;
    double more = look_decoded(fmin(1, mark->showed * share)) / mark->painted;
    Vec out;
    for (int k = 0; k < 3; k++) {
        out.v[k] = fmax(mark->was.v[k] * more, keep->exposure * mark->drawn.v[k]);
    }
    return out;
}

/* How bright a texel shows with its paint. */
static double shows(const Keep *keep, const Mark *mark, double strength)
{
    return look_luma(look_shown(each_times(whole_light(keep, mark, strength), *mark->albedo), 1, keep->lit->profile->ceiling));
}

static void show_span(void *context, size_t number)
{
    Keep *keep = context;
    for (size_t i = SPAN * number; i < SPAN * (number + 1) && i < keep->sample_count; i++) {
        keep->values[i] = keep->weights[i] * shows(keep, &keep->marks[keep->samples[i]], keep->strength);
    }
}

static size_t spans(size_t count) { return (count + SPAN - 1) / SPAN; }

/* The strength of the rays at which the level is as bright as asked. */
static double find_strength(Keep *keep, double goal)
{
    double low = 0.05 * keep->exposure, high = 40 * keep->exposure;
    for (int round = 0; round < ROUNDS; round++) {
        keep->strength = sqrt(low * high);
        parallel(spans(keep->sample_count), show_span, keep);
        *(total(keep->values, keep->sample_count) < goal ? &low : &high) = keep->strength;
    }
    return low;
}

/* The side of a single tile: a floor, a wall or a ceiling. A room has a ceiling and all else. */
static int side_of(const Keep *keep, const Mark *mark)
{
    bool ceiling = mark->up < DOWN;
    return keep->tiles ? mark->up >= -DOWN ? 0 : ceiling ? 2 : 1 : ceiling;
}

/* How much of a tile may be lifted. The floor under a floating deck keeps the shadow of the deck, and the edge of that shadow stays as soft
 * as the rays made it. */
static double open_part(const Keep *keep, Mark *mark)
{
    if (!keep->tiles || side_of(keep, mark)) {
        return 1;
    }
    if (!mark->known) {
        mark->cover = lit_cover(keep->lit, vec_add(mark->at, (Vec){{0, 0.03, 0}}));
        mark->known = true;
    }
    return 1 - mark->cover;
}

static void lift_row(void *context, size_t number)
{
    Keep *keep = context;
    for (size_t i = LIGHT_WIDTH * number; i < LIGHT_WIDTH * (number + 1); i++) {
        Mark *mark = &keep->marks[i];
        double more = mark->here && !mark->still ? rooms_gain(&keep->rooms, mark->at, side_of(keep, mark)) : 1;
        if (more > 1) {
            mark->gain *= pow(more, open_part(keep, mark));
        }
    }
}

/* Finds the cover of the texels under the samples. known says at first which ones they are. */
static void cover_row(void *context, size_t number)
{
    Keep *keep = context;
    for (size_t i = LIGHT_WIDTH * number; i < LIGHT_WIDTH * (number + 1); i++) {
        if (keep->marks[i].known) {
            keep->marks[i].known = false;
            (void)open_part(keep, &keep->marks[i]);
        }
    }
}

/* Lifts the rooms that show too little of their old light. */
static void raise_all(Keep *keep, double strength, bool tiles)
{
    keep->tiles = tiles;
    keep->strength = strength;
    if (tiles) {
        for (size_t i = 0; i < keep->sample_count; i++) {
            keep->marks[keep->samples[i]].known = true;
        }
        parallel(keep->texels / LIGHT_WIDTH, cover_row, keep);
    }
    parallel(spans(keep->sample_count), show_span, keep);
    RoomPlace *places = mem(keep->sample_count, sizeof *places);
    for (size_t i = 0; i < keep->sample_count; i++) {
        Mark *mark = &keep->marks[keep->samples[i]];
        places[i] = (RoomPlace){.at = mark->at, .side = side_of(keep, mark), .weight = keep->weights[i] * open_part(keep, mark),
                                .now = keep->weights[i] > 0 ? keep->values[i] / keep->weights[i] : 0, .was = mark->showed};
    }
    keep->rooms = rooms_measure(places, keep->sample_count, tiles ? SPOT : ROOM, tiles ? LEAST : SHARE);
    parallel(keep->texels / LIGHT_WIDTH, lift_row, keep);
}

/* Adds up what the rays gave, takes the light of the upper side of a sheet for its lower one, and leaves out what is far. */
static void read_layers(Keep *keep)
{
    const size_t *sheets = keep_sheets(&keep->lit->charts);
    Vec *rays = mem(keep->texels, sizeof *rays);
    for (size_t i = 0; i < keep->texels; i++) {
        for (size_t p = 0; p < PARTS; p++) {
            rays[i] = vec_add(rays[i], texel_light(keep->layers->parts[p], i));
        }
    }
    for (size_t i = 0; i < keep->texels; i++) {
        keep->marks[i].rays = rays[sheets[i] == SIZE_MAX ? i : sheets[i]];
        keep->marks[i].drawn = vec_add(texel_light(keep->layers->parts[PART_SUNS], i), texel_light(keep->layers->parts[PART_LIVE], i));
    }
    for (size_t i = 0; i < keep->layers->sample_count; i++) {
        if (!keep->marks[keep->layers->samples[i]].still) {
            keep->samples[keep->sample_count] = keep->layers->samples[i];
            keep->weights[keep->sample_count++] = keep->layers->weights[i];
        }
    }
    NEED(keep->sample_count, "the level has no wall that could keep its light");
}

/* The brightness that the level shall show: a share of what it showed. */
static double wanted_brightness(const Keep *keep)
{
    for (size_t i = 0; i < keep->sample_count; i++) {
        const Mark *mark = &keep->marks[keep->samples[i]];
        Vec stored;
        for (int k = 0; k < 3; k++) {
            stored.v[k] = look_encoded(fmin(1, mark->was.v[k] * mark->albedo->v[k]));
        }
        keep->values[i] = keep->weights[i] * look_luma(stored);
    }
    return keep->lit->profile->keeping.mean * total(keep->values, keep->sample_count);
}

void light_keep(const Lit *lit, Layers *layers, const OldLight *old, double exposure, const char *const *far, size_t far_count)
{
    MemMark mark = mem_mark();
    Keep keep = {.lit = lit, .layers = layers, .old = old, .texels = LIGHT_WIDTH * layers->height, .exposure = exposure, .far = far,
                 .far_count = far_count};
    keep.marks = mem(keep.texels, sizeof *keep.marks);
    keep.samples = mem(layers->sample_count, sizeof *keep.samples);
    keep.weights = mem(layers->sample_count, sizeof *keep.weights);
    keep.values = mem(layers->sample_count, sizeof *keep.values);
    parallel(lit->charts.count, mark_chart, &keep);
    read_layers(&keep);
    double goal = wanted_brightness(&keep);
    raise_all(&keep, find_strength(&keep, goal), false);
    raise_all(&keep, find_strength(&keep, goal), true); /* the rooms that were lifted make the level brighter, so the rest gives back */
    double strength = find_strength(&keep, goal);
    for (size_t i = 0; i < keep.texels; i++) {
        Vec light = keep.marks[i].here ? whole_light(&keep, &keep.marks[i], strength) : (Vec){0};
        for (size_t k = 0; k < 3; k++) {
            layers->parts[PART_LAMPS][3 * i + k] = keep.marks[i].here ? fmax(0, light.v[k] / exposure - keep.marks[i].drawn.v[k]) : 0;
        }
    }
    memset(layers->parts[PART_SKY], 0, 3 * keep.texels * sizeof *layers->parts[PART_SKY]);
    memset(layers->parts[PART_BOUNCE], 0, 3 * keep.texels * sizeof *layers->parts[PART_BOUNCE]);
    mem_free_since(mark);
}
