#include "core/light_layers.h"

#include <math.h>
#include <stdlib.h>

#include "core/collision.h"
#include "core/light_look.h"
#include "core/number.h"
#include "core/parallel.h"

enum {
    TEXELS = 256, /* texels of one block of work */
    PLACES = 16,  /* coarse places of one block of work */
    RIM = 2,      /* texels that open light runs on under a wall: the renderer blends one, and one more for the coarse mips */
    STEPS = 16,   /* places along an edge of a large triangle at which the level is measured */
    CHANNELS = 4,
    BESIDES = 9, /* a texel and all that touch it */
    ASKED = 5,   /* places along each side of a wall that tell which side of it the level sees */
};
static const double FAR = 1e30;
static const double EDGE = 0.01; /* two texels beside each other between which a light differs by more hold the edge of a shadow */

/* The light of one texel. Its reaches stand in the list of the block that made it. */
typedef struct {
    Direct light;
    const Reaches *list;
    size_t first, count;
    bool buried; /* the texel gets nothing since it lies in a wall */
} Texel;

/* What the rays of one coarse place meet. */
typedef struct {
    double open; /* how open the place is */
    uint32_t *texels;
    uint16_t *materials;
    size_t count;
    bool buried;
} Gathered;

typedef struct {
    double side; /* -1 for a face that has the level behind it */
    Ints columns, rows;
    Texel *texels;
    Texel **smooth;  /* what a texel becomes that the edge of a shadow crosses, or NULL */
    uint16_t *masks; /* a bit for each named light that reaches a texel */
    Gathered *places;
} Sheet;

/* A run of texels or of coarse places of one chart. */
typedef struct {
    size_t chart, first, end;
    Reaches reached, blended;
} Block;

typedef struct {
    Block *items;
    size_t count, room;
} Blocks;

typedef struct {
    const Lit *lit;
    Layers *out;
    Sheet *sheets;
    Blocks blocks, coarse;
    int named[SUNS + LAMPS]; /* the number of a light among the named ones, or -1 */
    double *first, *light, *back, *below;
} Bake;

/* On which side of a place of a wall the level lies: 1 before it, -1 behind it, or 0 when the place does not tell. A sheet of lava or water is
 * seen from both sides, and a cartridge turns its triangles either way. Before such a sheet no ray meets a front, and behind it most rays
 * do. Over a deck in the open no ray meets anything, and that is the sky. */
static int seen_side(const Lit *lit, Vec place, Vec flat)
{
    static const double ways[5][2] = {{0, 0}, {0.8, 0}, {-0.8, 0}, {0, 0.8}, {0, -0.8}};
    int fronts[2] = {0}, met = 0;
    for (int side = 0; side < 2; side++) {
        Vec out = vec_scaled(flat, side ? -1 : 1), axes[2], from = vec_add(place, vec_scaled(out, 0.03));
        turned_axes(out, 0, axes);
        for (size_t i = 0; i < COUNT(ways); i++) {
            Vec way = along_axes(axes, out, ways[i][0], ways[i][1], 1);
            Hit hit;
            bool meets = tracer_hit(lit->tracer, from, way, FAR, &hit);
            met += meets && !side;
            fronts[side] += meets && vec_dot(way, triangle_normal(lit->scene->faces.items[hit.face].corner)) < 0;
        }
    }
    return fronts[0] > 0 || (!met && flat.v[1] > 0) ? 1 : fronts[1] >= 3 ? -1 : 0;
}

/* Most places of a wall decide. One alone may lie under a step that stands on a floor, with a room below it, and look like a sheet. */
static void find_side(void *context, size_t number)
{
    Bake *bake = context;
    const Chart *chart = &bake->lit->charts.items[number];
    int sides = 0;
    for (int i = 0; i < ASKED * ASKED; i++) {
        int column = i % ASKED, row = i / ASKED;
        double x = (column + 0.5) / ASKED * (chart->size[0] - 1), y = (row + 0.5) / ASKED * (chart->size[1] - 1);
        Vec normal, place = chart_surface(&bake->lit->charts, chart, x, y, &normal);
        sides += seen_side(bake->lit, place, chart->normal);
    }
    bake->sheets[number].side = sides < 0 ? -1 : 1;
}

/* The light of a place of a chart, on the side of it that the level sees. The place may lie between texels. */
static Texel light_at(const Bake *bake, size_t number, double x, double y, Reaches *list)
{
    const Lit *lit = bake->lit;
    const Chart *chart = &lit->charts.items[number];
    double side = bake->sheets[number].side;
    Vec normal, place = chart_surface(&lit->charts, chart, x, y, &normal), flat = vec_scaled(chart->normal, side);
    if (side < 0) { /* the place lies a hundredth before the face, and has to go to the other side of it */
        place = vec_add(place, vec_scaled(flat, 0.02));
        normal = vec_scaled(normal, -1);
    }
    Texel out = {.list = list, .first = list->count};
    out.light = lit_direct(lit, place, normal, flat, lit->glow[lit->scene->faces.items[chart->members.items[0]].material], list);
    out.count = list->count - out.first;
    bool lighted = false;
    for (size_t i = out.first; i < list->count; i++) {
        lighted = lighted || list->items[i].share * list->items[i].open != 0;
    }
    out.buried = !lighted && lit_inside(lit, place);
    return out;
}

static void light_block(void *context, size_t number)
{
    Bake *bake = context;
    Block *block = &bake->blocks.items[number];
    size_t wide = (size_t)bake->lit->charts.items[block->chart].size[0];
    for (size_t i = block->first; i < block->end; i++) {
        size_t x = i % wide, y = i / wide;
        bake->sheets[block->chart].texels[i] = light_at(bake, block->chart, (double)x, (double)y, &block->reached);
    }
}

/* The numbers of a texel and of those that touch it, in a rectangle of texels. */
static size_t touching(const int size[static 2], size_t number, size_t out[static BESIDES])
{
    int x = (int)number % size[0], y = (int)number / size[0];
    size_t count = 0;
    for (int v = y > 0 ? y - 1 : 0; v < y + 2 && v < size[1]; v++) {
        for (int u = x > 0 ? x - 1 : 0; u < x + 2 && u < size[0]; u++) {
            out[count++] = (size_t)v * (size_t)size[0] + (size_t)u;
        }
    }
    return count;
}

/* Whether the walls let another part of some light through to two texels. Both lists are in the order of the lights. */
static bool differs(const Texel *a, const Texel *b)
{
    const Reach *x = a->list->items + a->first, *y = b->list->items + b->first;
    for (size_t i = 0, k = 0; i < a->count && k < b->count;) {
        if (x[i].light == y[k].light) {
            if (fabs(x[i++].open - y[k++].open) > EDGE) {
                return true;
            }
        } else if (x[i].light < y[k].light) {
            i++;
        } else {
            k++;
        }
    }
    return false;
}

/* Whether the edge of a shadow runs beside an open texel. */
static bool on_edge(const Texel *texels, const int size[static 2], size_t number)
{
    size_t near[BESIDES], count = touching(size, number, near);
    for (size_t i = 0; !texels[number].buried && i < count; i++) {
        if (!texels[near[i]].buried && differs(&texels[number], &texels[near[i]])) {
            return true;
        }
    }
    return false;
}

/* The mean of the light of some places. The part of a light that the walls let through counts by its share, so the light without walls times
 * that part is again the light that the places get. */
static Texel mean_of(const Texel *texels, size_t count, Reaches *list)
{
    struct {
        double share, given, open;
        size_t count;
    } sums[SUNS + LAMPS] = {0};
    Texel out = {.list = list, .first = list->count};
    for (size_t t = 0; t < count; t++) {
        const Direct *light = &texels[t].light;
        out.light.suns = vec_add(out.light.suns, vec_scaled(light->suns, 1.0 / (double)count));
        out.light.live = vec_add(out.light.live, vec_scaled(light->live, 1.0 / (double)count));
        out.light.lamps = vec_add(out.light.lamps, vec_scaled(light->lamps, 1.0 / (double)count));
        for (size_t i = texels[t].first; i < texels[t].first + texels[t].count; i++) {
            const Reach *reach = &texels[t].list->items[i];
            sums[reach->light].share += reach->share;
            sums[reach->light].given += reach->share * reach->open;
            sums[reach->light].open += reach->open;
            sums[reach->light].count++;
        }
    }
    for (size_t i = 0; i < COUNT(sums); i++) {
        if (sums[i].count) {
            double open = sums[i].share > 0 ? sums[i].given / sums[i].share : sums[i].open / (double)sums[i].count;
            PUSH(list, (Reach){.share = sums[i].share / (double)count, .open = open, .light = i});
        }
    }
    out.count = list->count - out.first;
    return out;
}

/* A texel that the edge of a shadow crosses takes the mean of four places in it, so a slanted edge has no steps. */
static void smooth_block(void *context, size_t number)
{
    Bake *bake = context;
    Block *block = &bake->blocks.items[number];
    const int *size = bake->lit->charts.items[block->chart].size;
    Sheet *sheet = &bake->sheets[block->chart];
    Reaches list = {0};
    for (size_t i = block->first; i < block->end; i++) {
        if (!on_edge(sheet->texels, size, i)) {
            continue;
        }
        list.count = 0;
        Texel open[4];
        size_t count = 0;
        int x = (int)i % size[0], y = (int)i / size[0];
        for (int k = 0; k < 4; k++) {
            Texel made = light_at(bake, block->chart, x + (k % 2 ? 0.25 : -0.25), y + (k / 2 ? 0.25 : -0.25), &list);
            if (!made.buried) {
                open[count++] = made;
            }
        }
        if (count) {
            sheet->smooth[i] = mem(1, sizeof **sheet->smooth);
            *sheet->smooth[i] = mean_of(open, count, &block->blended);
        }
    }
}

/* The named lights that reach a texel, and what the walls let through of each. */
typedef struct {
    unsigned mask;
    double open[NAMED];
} Seen;

static Seen seen_at(const Bake *bake, const Texel *texel)
{
    Seen out = {0};
    for (size_t i = texel->first; i < texel->first + texel->count; i++) {
        const Reach *reach = &texel->list->items[i];
        int named = bake->named[reach->light];
        if (named >= 0) {
            out.mask |= 1U << (unsigned)named;
            out.open[named] = reach->open;
        }
    }
    return out;
}

/* Gives a texel in a wall the mean of the open ones beside it. */
static void take_from(Texel *texels, Seen *seen, size_t number, const size_t *from, size_t count)
{
    Direct sum = {0};
    Seen all = {0};
    int counts[NAMED] = {0};
    for (size_t i = 0; i < count; i++) {
        const Direct *light = &texels[from[i]].light;
        sum.suns = vec_add(sum.suns, light->suns);
        sum.live = vec_add(sum.live, light->live);
        sum.lamps = vec_add(sum.lamps, light->lamps);
        all.mask |= seen[from[i]].mask;
        for (size_t k = 0; k < NAMED; k++) {
            bool has = seen[from[i]].mask >> k & 1U;
            all.open[k] += has ? seen[from[i]].open[k] : 0;
            counts[k] += has;
        }
    }
    for (size_t k = 0; k < NAMED; k++) {
        all.open[k] /= counts[k] ? counts[k] : 1;
    }
    double part = 1.0 / (double)count;
    texels[number].light = (Direct){vec_scaled(sum.suns, part), vec_scaled(sum.live, part), vec_scaled(sum.lamps, part)};
    seen[number] = all;
}

/* The renderer blends a texel in a wall into the floor that a player sees, so light runs on into the first ones. */
static void light_the_rim(const Chart *chart, Texel *texels, Seen *seen)
{
    size_t size = chart_size(chart);
    bool *found = mem(size, sizeof *found);
    for (int round = 0; round < RIM; round++) {
        for (size_t i = 0; i < size; i++) {
            size_t near[BESIDES], count = 0, all = texels[i].buried ? touching(chart->size, i, near) : 0;
            for (size_t k = 0; k < all; k++) {
                if (!texels[near[k]].buried) {
                    near[count++] = near[k];
                }
            }
            if (count) {
                take_from(texels, seen, i, near, count);
                found[i] = true;
            }
        }
        for (size_t i = 0; i < size; i++) { /* one that was found serves the next round alone */
            texels[i].buried = texels[i].buried && !found[i];
        }
    }
}

static void put_texel(double *image, size_t texel, Vec light)
{
    for (size_t k = 0; k < 3; k++) {
        image[3 * texel + k] = light.v[k];
    }
}

/* Writes the light of a chart into the image. */
static void finish_chart(void *context, size_t number)
{
    Bake *bake = context;
    const Chart *chart = &bake->lit->charts.items[number];
    Sheet *sheet = &bake->sheets[number];
    size_t size = chart_size(chart);
    Seen *seen = mem(size, sizeof *seen);
    for (size_t i = 0; i < size; i++) {
        if (sheet->smooth[i]) {
            sheet->texels[i] = *sheet->smooth[i];
        }
        seen[i] = seen_at(bake, &sheet->texels[i]);
    }
    light_the_rim(chart, sheet->texels, seen);
    for (size_t i = 0; i < size; i++) {
        size_t texel = chart_texel(chart, (int)i % chart->size[0], (int)i / chart->size[0]);
        put_texel(bake->out->parts[PART_SUNS], texel, sheet->texels[i].light.suns);
        put_texel(bake->out->parts[PART_LIVE], texel, sheet->texels[i].light.live);
        put_texel(bake->out->parts[PART_LAMPS], texel, sheet->texels[i].light.lamps);
        for (size_t k = 0; k < bake->out->named_count; k++) {
            bake->out->named[k].open[texel] = (float)seen[i].open[k];
        }
        sheet->masks[i] = (uint16_t)seen[i].mask;
    }
}

/* Notes which named lights reach one texel. */
static void note_meetings(Bake *bake)
{
    for (size_t c = 0; c < bake->lit->charts.count; c++) {
        for (size_t i = 0; i < chart_size(&bake->lit->charts.items[c]); i++) {
            unsigned mask = bake->sheets[c].masks[i];
            for (size_t k = 0; k < bake->out->named_count; k++) {
                bake->out->named[k].meets |= mask >> k & 1U ? mask & ~(1U << k) : 0;
            }
        }
    }
}

/* What the rays of some coarse places meet. */
static void gather_block(void *context, size_t number)
{
    Bake *bake = context;
    const Lit *lit = bake->lit;
    const Block *block = &bake->coarse.items[number];
    const Chart *chart = &lit->charts.items[block->chart];
    Sheet *sheet = &bake->sheets[block->chart];
    size_t rays = lit->profile->rays;
    for (size_t i = block->first; i < block->end; i++) {
        int x = sheet->columns.items[i % sheet->columns.count], y = sheet->rows.items[i / sheet->columns.count];
        Gathered *out = &sheet->places[i];
        Vec normal, axes[2], place = chart_surface(&lit->charts, chart, x, y, &normal);
        out->buried = lit_inside(lit, place);
        out->texels = mem(rays, sizeof *out->texels);
        out->materials = mem(rays, sizeof *out->materials);
        turned_axes(normal, (unsigned)(5 * (x / COARSE) + 3 * (y / COARSE)) % 16, axes);
        for (size_t r = 0; r < rays; r++) {
            const double *d = lit->directions[r].v;
            Hit hit;
            if (!tracer_hit(lit->tracer, place, along_axes(axes, normal, d[0], d[1], d[2]), FAR, &hit)) {
                out->open += 1;
                continue;
            }
            out->open += fmin(hit.distance / lit->profile->reach, 1);
            out->texels[out->count] = (uint32_t)charts_texel(&lit->charts, hit.face, hit.u, hit.v);
            out->materials[out->count++] = (uint16_t)lit->scene->faces.items[hit.face].material;
        }
        out->open /= (double)rays;
    }
}

/* A place in a wall takes what the nearest open one meets. Its dark would else spread over the floor round a pillar, as far as the next
 * place. */
static void open_places(Sheet *sheet)
{
    size_t wide = sheet->columns.count, count = wide * sheet->rows.count;
    for (size_t i = 0; i < count; i++) {
        long nearest = -1;
        size_t from = i;
        for (size_t k = 0; sheet->places[i].buried && k < count; k++) {
            long x = sheet->columns.items[k % wide] - sheet->columns.items[i % wide], y = sheet->rows.items[k / wide] - sheet->rows.items[i / wide];
            if (!sheet->places[k].buried && (nearest < 0 || x * x + y * y < nearest)) {
                nearest = x * x + y * y;
                from = k;
            }
        }
        if (from != i) {
            sheet->places[i] = sheet->places[from];
            sheet->places[i].buried = true;
        }
    }
}

/* The weak light on a chart: the sky on what faces up, and the ground on what faces down. */
static void weak_chart(void *context, size_t number)
{
    Bake *bake = context;
    const LightProfile *profile = bake->lit->profile;
    const Chart *chart = &bake->lit->charts.items[number];
    Sheet *sheet = &bake->sheets[number];
    open_places(sheet);
    size_t count = sheet->columns.count * sheet->rows.count;
    Vec *sky = mem(count, sizeof *sky), *ground = mem(count, sizeof *ground);
    double up = fmin(1, fmax(0, (1 + chart->normal.v[1]) / 2));
    for (size_t i = 0; i < count; i++) {
        double part = look_sky(sheet->places[i].open, profile->contact);
        sky[i] = vec_scaled(profile->sky, part * up);
        ground[i] = vec_scaled(profile->ground, part * (1 - up));
    }
    chart_spread(chart, sky, bake->out->parts[PART_SKY]);
    chart_spread(chart, ground, bake->below);
}

/* The light that comes back to a chart from what its rays meet. */
static void bounce_chart(void *context, size_t number)
{
    Bake *bake = context;
    const Sheet *sheet = &bake->sheets[number];
    size_t count = sheet->columns.count * sheet->rows.count;
    Vec *values = mem(count, sizeof *values);
    for (size_t i = 0; i < count; i++) {
        const Gathered *place = &sheet->places[i];
        for (size_t n = 0; n < place->count; n++) {
            const double *light = bake->light + (size_t)3 * place->texels[n], *albedo = bake->lit->scene->materials[place->materials[n]].albedo.v;
            for (size_t k = 0; k < 3; k++) {
                values[i].v[k] += light[k] * albedo[k] / (double)bake->lit->profile->rays;
            }
        }
    }
    chart_spread(&bake->lit->charts.items[number], values, bake->back);
}

static void add_blocks(Blocks *blocks, size_t chart, size_t count, size_t step)
{
    for (size_t first = 0; first < count; first += step) {
        PUSH(blocks, (Block){.chart = chart, .first = first, .end = first + step < count ? first + step : count});
    }
}

/* Lights every texel with the suns and the lamps. */
static void light_all(Bake *bake)
{
    size_t charts = bake->lit->charts.count;
    parallel(charts, find_side, bake);
    parallel(bake->blocks.count, light_block, bake);
    parallel(bake->blocks.count, smooth_block, bake);
    parallel(charts, finish_chart, bake);
    note_meetings(bake);
}

/* Each round gathers the first light and the bounce of the round before, so light adds up and is counted once. */
static void bounce_all(Bake *bake, size_t numbers)
{
    double **parts = bake->out->parts;
    parallel(bake->coarse.count, gather_block, bake);
    parallel(bake->lit->charts.count, weak_chart, bake);
    for (size_t i = 0; i < numbers; i++) {
        bake->first[i] = parts[PART_SUNS][i] + parts[PART_LIVE][i] + parts[PART_LAMPS][i] + parts[PART_SKY][i] + bake->below[i];
    }
    for (size_t round = 0; round < bake->lit->profile->bounces; round++) {
        for (size_t i = 0; i < numbers; i++) {
            bake->light[i] = bake->first[i] + bake->back[i];
        }
        memset(bake->back, 0, numbers * sizeof *bake->back);
        parallel(bake->lit->charts.count, bounce_chart, bake);
    }
    for (size_t i = 0; i < numbers; i++) {
        parts[PART_BOUNCE][i] = bake->back[i] + bake->below[i];
    }
}

/* Spreads places over every triangle by its surface: the texel under each, and the surface that it stands for. */
static void add_samples(const Lit *lit, Layers *out)
{
    size_t room = 0;
    for (int fill = 0; fill < 2; fill++) {
        for (size_t i = 0; i < lit->scene->faces.count; i++) {
            Vec cross = triangle_normal(lit->scene->faces.items[i].corner);
            double twice = sqrt(vec_dot(cross, cross));
            if (twice / 2 < 1e-9) {
                continue;
            }
            int steps = (int)sqrt(twice) + 1;
            steps = steps > STEPS ? STEPS : steps;
            room += (size_t)(steps * (steps + 1) / 2);
            for (int a = 0; fill && a < steps; a++) {
                for (int b = 0; b < steps - a; b++) {
                    out->samples[out->sample_count] = charts_texel(&lit->charts, i, (a + 1 / 3.0) / steps, (b + 1 / 3.0) / steps);
                    out->weights[out->sample_count++] = twice / (steps * (steps + 1));
                }
            }
        }
        if (!fill) {
            out->samples = mem(room, sizeof *out->samples);
            out->weights = mem(room, sizeof *out->weights);
        }
    }
}

/* Lists the suns and the live lamps. */
static void add_named(Bake *bake, size_t texels)
{
    const LightProfile *profile = bake->lit->profile;
    for (size_t i = 0; i < profile->sun_count + profile->lamp_count; i++) {
        const Lamp *lamp = i < profile->sun_count ? nullptr : &profile->lamps[i - profile->sun_count];
        bake->named[i] = -1;
        if (!lamp || lamp->live) {
            bake->named[i] = (int)bake->out->named_count;
            bake->out->named[bake->out->named_count++] =
                (Named){.name = lamp ? lamp->name : profile->suns[i].name, .open = mem(texels, sizeof(float))};
        }
    }
}

Layers layers_bake(const Lit *lit)
{
    NEED(lit->scene->material_count <= UINT16_MAX, "the level has too many materials");
    Layers out = {.height = lit->charts.height};
    size_t texels = LIGHT_WIDTH * out.height, numbers = 3 * texels;
    for (size_t p = 0; p < PARTS; p++) {
        out.parts[p] = mem(numbers, sizeof *out.parts[p]);
    }
    Bake bake = {.lit = lit, .out = &out};
    add_named(&bake, texels);
    add_samples(lit, &out);
    MemMark mark = mem_mark(); /* all from here on serves the bake alone */
    bake.sheets = mem(lit->charts.count, sizeof *bake.sheets);
    bake.first = mem(numbers, sizeof *bake.first);
    bake.light = mem(numbers, sizeof *bake.light);
    bake.back = mem(numbers, sizeof *bake.back);
    bake.below = mem(numbers, sizeof *bake.below);
    for (size_t i = 0; i < lit->charts.count; i++) {
        const Chart *chart = &lit->charts.items[i];
        Sheet *sheet = &bake.sheets[i];
        size_t size = chart_size(chart);
        *sheet = (Sheet){.columns = coarse_places(chart->size[0]), .rows = coarse_places(chart->size[1]),
                         .texels = mem(size, sizeof *sheet->texels), .smooth = (Texel **)mem(size, sizeof *sheet->smooth),
                         .masks = mem(size, sizeof *sheet->masks)};
        size_t places = sheet->columns.count * sheet->rows.count;
        sheet->places = mem(places, sizeof *sheet->places);
        add_blocks(&bake.blocks, i, size, TEXELS);
        add_blocks(&bake.coarse, i, places, PLACES);
    }
    light_all(&bake);
    bounce_all(&bake, numbers);
    mem_free_since(mark);
    return out;
}

static size_t bits(unsigned mask)
{
    size_t out = 0;
    for (; mask; mask >>= 1U) {
        out += mask & 1U;
    }
    return out;
}

void layers_channels(const Layers *layers, int out[static NAMED])
{
    for (size_t i = 0; i < NAMED; i++) {
        out[i] = -1;
    }
    for (size_t round = 0; round < layers->named_count; round++) {
        size_t next = NAMED; /* the one that meets the most others comes first, and of equal ones the first name */
        for (size_t i = 0; i < layers->named_count; i++) {
            const Named *a = &layers->named[i], *b = next < NAMED ? &layers->named[next] : nullptr;
            bool before = !b || bits(a->meets) > bits(b->meets) || (bits(a->meets) == bits(b->meets) && strcmp(a->name, b->name) < 0);
            next = out[i] < 0 && before ? i : next;
        }
        unsigned taken = 0;
        for (size_t i = 0; i < layers->named_count; i++) {
            taken |= layers->named[next].meets >> i & 1U && out[i] >= 0 ? 1U << (unsigned)out[i] : 0;
        }
        unsigned channel = 0;
        while (taken >> channel & 1U) {
            channel++;
        }
        NEED(channel < CHANNELS, "%s meets lights in all four channels: fewer lamps may be live, or their ranges must shrink",
             layers->named[next].name);
        out[next] = (int)channel;
    }
}

double layers_judge(const Layers *layers, const LightProfile *profile, double floor, double *ratio)
{
    size_t count = layers->sample_count;
    Vec *key = mem(count, sizeof *key), *fill = mem(count, sizeof *fill);
    Weighed *rows = mem(count, sizeof *rows);
    for (size_t i = 0; i < count; i++) {
        size_t texel = layers->samples[i];
        key[i] = vec_add(vec_add(texel_light(layers->parts[PART_SUNS], texel), texel_light(layers->parts[PART_LIVE], texel)),
                         texel_light(layers->parts[PART_LAMPS], texel));
        fill[i] = vec_add(texel_light(layers->parts[PART_SKY], texel), texel_light(layers->parts[PART_BOUNCE], texel));
        rows[i] = (Weighed){look_luma(vec_add(key[i], fill[i])), layers->weights[i]};
    }
    *ratio = look_key_to_fill(key, fill, layers->weights, count);
    NEED(*ratio >= profile->least_ratio && *ratio <= profile->most_ratio, "key to fill is %.2f and the profile allows %g to %g", *ratio,
         profile->least_ratio, profile->most_ratio);
    return look_expose(rows, count, profile->percentile, floor * profile->match, profile->ceiling);
}
