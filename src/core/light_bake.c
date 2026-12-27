#include "core/light_bake.h"

#include <math.h>
#include <stdlib.h>

#include "core/collision.h"
#include "core/number.h"
#include "core/rays.h"
#include "core/schema.h"

enum {
    WIDTH = 1024, /* texels of a row of the image */
    HIGHEST = 4096,
    COARSE = 4, /* texels between two places at which the light of other surfaces is gathered */
    STEPS = 16, /* places along an edge of a large triangle at which its brightness is measured */
    HALVINGS = 30,
};
static const double FLAT = 0.999; /* the least cosine between two triangles of one chart */
static const double LIFT = 0.01;  /* metres from the surface at which a ray starts, so it does not hit its own triangle */
static const double NUDGE = 0.01; /* metres from the border of a triangle at which a ray starts */
static const double FAR = 1e30;
static const double LUMA[3] = {0.2126, 0.7152, 0.0722};

/* ambient is linear light. reach is the distance in metres within which a surface holds it off. */
typedef struct {
    double texels_per_metre, reach;
    size_t rays, bounces;
    Vec ambient;
} Settings;

typedef struct {
    double u, v;
} Point;

/* Triangles of one instance that lie in one plane and share edges, with their place in the image. */
typedef struct {
    Ints members;
    Vec axes[2];
    double low[2], scale[2]; /* scale is in texels for each metre along each axis */
    int size[2], corner[2];
    Point (*planes)[3]; /* the corners of each member along the axes */
} Chart;

typedef struct {
    const Settings *settings;
    Scene scene;
    SceneFaces faces;
    Tracer *tracer;
    Chart *charts;
    size_t chart_count;
    size_t height;
    size_t *chart_of; /* of each face */
    Vec *directions;
} Bake;

/* An edge of a triangle, its ends in order. */
typedef struct {
    int instance;
    Vec ends[2];
    int face;
} Edge;

static int by_vec(Vec a, Vec b)
{
    for (int k = 0; k < 3; k++) {
        if (a.v[k] != b.v[k]) {
            return a.v[k] < b.v[k] ? -1 : 1;
        }
    }
    return 0;
}

static int same_edge(const Edge *a, const Edge *b)
{
    if (a->instance != b->instance) {
        return a->instance < b->instance ? -1 : 1;
    }
    int first = by_vec(a->ends[0], b->ends[0]);
    return first ? first : by_vec(a->ends[1], b->ends[1]);
}

static int by_edge(const void *a, const void *b)
{
    const Edge *x = a, *y = b;
    int order = same_edge(x, y);
    return order ? order : (x->face > y->face) - (x->face < y->face);
}

static int top_of(int *parent, int i)
{
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
    }
    return i;
}

/* Joins the triangles of one instance over shared edges where they lie in one plane. Answers for each its group, named by its first
 * triangle. A thin wall has the triangles of both its sides on one edge. Three that face one way lie on each other. */
static int *group_faces(const SceneFaces *faces)
{
    Edge *edges = mem(3 * faces->count, sizeof *edges);
    Vec *normals = mem(faces->count, sizeof *normals);
    int *parent = mem(faces->count, sizeof *parent);
    for (size_t i = 0; i < 3 * faces->count; i++) {
        const SceneFace *face = &faces->items[i / 3];
        Vec a = face->corner[i % 3], b = face->corner[(i + 1) % 3];
        bool turned = by_vec(a, b) > 0;
        edges[i] = (Edge){face->instance, {turned ? b : a, turned ? a : b}, (int)(i / 3)};
        normals[i / 3] = unit_vec(triangle_normal(face->corner));
        parent[i / 3] = (int)(i / 3);
    }
    qsort(edges, 3 * faces->count, sizeof *edges, by_edge);
    for (size_t start = 0, end; start < 3 * faces->count; start = end) {
        for (end = start + 1; end < 3 * faces->count && !same_edge(&edges[start], &edges[end]); end++) {
        }
        for (size_t i = start; i < end; i++) {
            int same[3];
            size_t count = 0;
            for (size_t k = start; k < end; k++) {
                if (vec_dot(normals[edges[i].face], normals[edges[k].face]) > FLAT) {
                    same[count < 2 ? count : 2] = edges[k].face;
                    count++;
                }
            }
            if (count == 2) {
                int one = top_of(parent, same[0]), other = top_of(parent, same[1]);
                parent[one > other ? one : other] = one > other ? other : one;
            }
        }
    }
    for (size_t i = 0; i < faces->count; i++) {
        parent[i] = top_of(parent, (int)i);
    }
    return parent;
}

/* The least and the largest value along an axis of the corners of a chart. */
static void extent(const SceneFaces *faces, const Ints *members, Vec axis, double *low, double *high)
{
    *low = INFINITY;
    *high = -INFINITY;
    for (size_t i = 0; i < 3 * members->count; i++) {
        double value = vec_dot(faces->items[members->items[i / 3]].corner[i % 3], axis);
        *low = fmin(*low, value);
        *high = fmax(*high, value);
    }
}

/* Two axes of a wall. The first runs along the side that gives the smallest rectangle around it, so the texels of a square wall follow
 * its sides and not the diagonal that its two triangles share. Of equal ones the longest side wins. */
static void set_axes(Chart *chart, const SceneFaces *faces)
{
    double largest = -1, best = INFINITY, longest = 0;
    Vec normal = {0};
    for (size_t i = 0; i < chart->members.count; i++) {
        Vec cross = triangle_normal(faces->items[chart->members.items[i]].corner);
        if (vec_dot(cross, cross) > largest) {
            largest = vec_dot(cross, cross);
            normal = unit_vec(cross);
        }
    }
    bool chosen = false;
    for (size_t i = 0; i < 3 * chart->members.count; i++) {
        const Vec *corner = faces->items[chart->members.items[i / 3]].corner;
        Vec way = vec_minus(corner[(i + 1) % 3], corner[i % 3]);
        if (way.v[0] == 0 && way.v[1] == 0 && way.v[2] == 0) {
            continue;
        }
        Vec first = unit_vec(way), second = unit_vec(vec_cross(normal, first));
        double low[2], high[2];
        extent(faces, &chart->members, first, &low[0], &high[0]);
        extent(faces, &chart->members, second, &low[1], &high[1]);
        double size = rounded((high[0] - low[0]) * (high[1] - low[1]), 6), length = rounded(vec_dot(way, way), 6);
        if (size < best || (size == best && length > longest)) {
            best = size;
            longest = length;
            chart->axes[0] = first;
            chart->axes[1] = second;
            chosen = true;
        }
    }
    NEED(chosen, "a wall has no side with a length");
}

static const Chart *sorted_charts; /* of the sort at hand */

static int by_size(const void *a, const void *b)
{
    const int *x = a, *y = b;
    const Chart *p = &sorted_charts[*x], *q = &sorted_charts[*y];
    if (p->size[1] != q->size[1]) {
        return q->size[1] - p->size[1];
    }
    return p->size[0] != q->size[0] ? q->size[0] - p->size[0] : *x - *y;
}

/* Makes the charts and their places in the image. A chart has a texel in the middle of its border on each side, so the renderer may blend
 * neighbours and never reads another chart. */
static void make_charts(Bake *bake)
{
    const SceneFaces *faces = &bake->faces;
    const int *group = group_faces(faces);
    bake->charts = mem(faces->count, sizeof *bake->charts);
    bake->chart_of = mem(faces->count, sizeof *bake->chart_of);
    for (size_t i = 0; i < faces->count; i++) {
        bake->chart_of[i] = group[i] == (int)i ? bake->chart_count++ : bake->chart_of[group[i]];
        PUSH(&bake->charts[bake->chart_of[i]].members, (int)i);
    }
    int *order = mem(bake->chart_count, sizeof *order);
    for (size_t i = 0; i < bake->chart_count; i++) {
        Chart *chart = &bake->charts[i];
        order[i] = (int)i;
        set_axes(chart, faces);
        for (int k = 0; k < 2; k++) {
            double high;
            extent(faces, &chart->members, chart->axes[k], &chart->low[k], &high);
            double wide = high - chart->low[k];
            chart->size[k] = (int)(wide * bake->settings->texels_per_metre) + 2;
            chart->scale[k] = wide > 1e-6 ? (chart->size[k] - 1) / wide : 0;
        }
        NEED(chart->size[0] <= WIDTH, "a wall of the level does not fit the light image");
        chart->planes = mem(chart->members.count, sizeof *chart->planes);
        for (size_t m = 0; m < 3 * chart->members.count; m++) {
            Vec at = faces->items[chart->members.items[m / 3]].corner[m % 3];
            chart->planes[m / 3][m % 3] = (Point){vec_dot(at, chart->axes[0]), vec_dot(at, chart->axes[1])};
        }
    }
    NEED(bake->chart_count, "the level draws nothing that light could fall on");
    sorted_charts = bake->charts;
    qsort(order, bake->chart_count, sizeof *order, by_size);
    int x = 0, y = 0, row = 0;
    for (size_t i = 0; i < bake->chart_count; i++) {
        Chart *chart = &bake->charts[order[i]];
        if (x + chart->size[0] > WIDTH) {
            x = 0;
            y += row;
            row = 0;
        }
        chart->corner[0] = x;
        chart->corner[1] = y;
        x += chart->size[0];
        row = chart->size[1] > row ? chart->size[1] : row;
    }
    bake->height = (size_t)y + (size_t)row;
    NEED(bake->height <= HIGHEST, "the light image would be %zu texels high", bake->height);
}

/* How far a place lies outside of a triangle in the plane, squared, and the weights of its nearest place in it. */
static double nearest(double u, double v, const Point p[static 3], double weights[static 3])
{
    double area = (p[1].u - p[0].u) * (p[2].v - p[0].v) - (p[2].u - p[0].u) * (p[1].v - p[0].v);
    if (area != 0) {
        double second = ((u - p[0].u) * (p[2].v - p[0].v) - (p[2].u - p[0].u) * (v - p[0].v)) / area;
        double third = ((p[1].u - p[0].u) * (v - p[0].v) - (u - p[0].u) * (p[1].v - p[0].v)) / area;
        if (second >= 0 && third >= 0 && second + third <= 1) {
            weights[0] = 1 - second - third;
            weights[1] = second;
            weights[2] = third;
            return 0;
        }
    }
    double best = FAR;
    weights[0] = 1;
    weights[1] = weights[2] = 0;
    for (int i = 0; i < 3; i++) {
        Point a = p[i], b = p[(i + 1) % 3];
        double length = (b.u - a.u) * (b.u - a.u) + (b.v - a.v) * (b.v - a.v);
        double part = length != 0 ? fmin(fmax(((u - a.u) * (b.u - a.u) + (v - a.v) * (b.v - a.v)) / length, 0), 1) : 0;
        double away = pow(a.u + (b.u - a.u) * part - u, 2) + pow(a.v + (b.v - a.v) * part - v, 2);
        if (away < best) {
            best = away;
            weights[i] = 1 - part;
            weights[(i + 1) % 3] = part;
            weights[(i + 2) % 3] = 0;
        }
    }
    return best;
}

static Vec weighed(const Vec corner[static 3], const double w[static 3])
{
    Vec out;
    for (int k = 0; k < 3; k++) {
        out.v[k] = w[0] * corner[0].v[k] + w[1] * corner[1].v[k] + w[2] * corner[2].v[k];
    }
    return out;
}

/* The place and the normal under a texel of a chart. A texel outside of the triangles takes their nearest place. */
static Vec surface_at(const Bake *bake, const Chart *chart, int x, int y, Vec *normal)
{
    double u = chart->low[0] + (chart->scale[0] != 0 ? x / chart->scale[0] : 0);
    double v = chart->low[1] + (chart->scale[1] != 0 ? y / chart->scale[1] : 0);
    double best = FAR, weights[3] = {1, 0, 0};
    int member = chart->members.items[0];
    for (size_t i = 0; i < chart->members.count && best > 0; i++) {
        double have[3], away = nearest(u, v, chart->planes[i], have);
        if (away < best) {
            best = away;
            memcpy(weights, have, sizeof weights);
            member = chart->members.items[i];
        }
    }
    const SceneFace *face = &bake->faces.items[member];
    /* A step to the middle, so a ray from a border does not start in the wall that meets it there. It has one length for every triangle: a
     * part of the way would be longer on a large one, and two parts of one floor would show a shadow at two places. */
    static const double middle[3] = {1 / 3.0, 1 / 3.0, 1 / 3.0};
    double away = vec_apart(weighed(face->corner, weights), weighed(face->corner, middle)), part = away > NUDGE ? NUDGE / away : 1;
    for (int k = 0; k < 3; k++) {
        weights[k] = (1 - part) * weights[k] + part / 3;
    }
    Vec flat = unit_vec(triangle_normal(face->corner)), smooth = unit_vec(weighed(face->normal, weights));
    *normal = vec_dot(smooth, flat) <= 0 ? flat : smooth;
    return vec_add(weighed(face->corner, weights), vec_scaled(flat, LIFT));
}

static double halton(unsigned index, unsigned base)
{
    double out = 0, part = 1;
    for (; index; index /= base) {
        part /= base;
        out += part * (index % base);
    }
    return out;
}

/* Directions around +z, more of them where the cosine is large, so every ray counts the same. The points of a Halton sequence that fall
 * in the unit disc are lifted onto the ball. */
static Vec *hemisphere(size_t count)
{
    Vec *out = mem(count, sizeof *out);
    size_t made = 0;
    for (unsigned index = 1; made < count; index++) {
        double x = 2 * halton(index, 2) - 1, y = 2 * halton(index, 3) - 1, left = 1 - x * x - y * y;
        if (left > 0) {
            out[made++] = (Vec){{x, y, pow(left, 0.5)}};
        }
    }
    return out;
}

/* Two axes across a normal, turned by one of 16 steps, so that neighbours do not use the same rays. */
static void turned_axes(Vec normal, unsigned turn, Vec out[static 2])
{
    double x = normal.v[0], y = normal.v[1], z = normal.v[2], sign = z >= 0 ? 1 : -1, a = -1 / (sign + z), b = x * y * a;
    Vec p = {{1 + sign * x * x * a, sign * b, -sign * x}}, q = {{b, sign + y * y * a, -y}};
    double s = 2 * halton(turn + 1, 2) - 1, c = 2 * halton(turn + 1, 3) - 1, length = pow(s * s + c * c, 0.5);
    s = length != 0 ? s / length : 0;
    c = length != 0 ? c / length : 1;
    for (int k = 0; k < 3; k++) {
        out[0].v[k] = c * p.v[k] + s * q.v[k];
        out[1].v[k] = c * q.v[k] - s * p.v[k];
    }
}

/* The light of one lamp, before its colour: four rays to its corners, each with its cosine. A ray that starts behind the wall, whose own
 * normal is flat, is blocked: a rounded normal leans over the rim and would let it in. */
static double lamp_light(const Bake *bake, const Lamp *lamp, Vec place, Vec normal, Vec flat)
{
    static const double ball[4][3] = {{1, 1, 1}, {1, -1, -1}, {-1, 1, -1}, {-1, -1, 1}};
    Vec way = vec_minus(lamp->at, place);
    double square = vec_dot(way, way), range = lamp->range * lamp->range;
    if (square >= range) {
        return 0;
    }
    double fade = square / range, strength = lamp->intensity * pow(1 - fade * fade, 2) / (square + lamp->radius * lamp->radius);
    double size = lamp->radius * pow(3, -0.5), sum = 0;
    for (int i = 0; i < 4; i++) {
        Vec ray = {{way.v[0] + ball[i][0] * size, way.v[1] + ball[i][1] * size, way.v[2] + ball[i][2] * size}};
        double cosine = vec_dot(ray, normal);
        Hit hit;
        if (cosine > 0 && vec_dot(ray, flat) > 0 && !tracer_hit(bake->tracer, place, ray, 1, true, &hit)) {
            sum += cosine / pow(vec_dot(ray, ray), 0.5);
        }
    }
    return strength * sum / 4;
}

static size_t texel_of(const Bake *bake, size_t face, double u, double v)
{
    const Chart *chart = &bake->charts[bake->chart_of[face]];
    int at[2];
    for (int k = 0; k < 2; k++) {
        double c[3];
        for (int i = 0; i < 3; i++) {
            c[i] = (vec_dot(bake->faces.items[face].corner[i], chart->axes[k]) - chart->low[k]) * chart->scale[k];
        }
        int texel = (int)(c[0] + (c[1] - c[0]) * u + (c[2] - c[0]) * v + 0.5);
        texel = texel > chart->size[k] - 1 ? chart->size[k] - 1 : texel;
        at[k] = chart->corner[k] + (texel < 0 ? 0 : texel);
    }
    return (size_t)at[1] * WIDTH + (size_t)at[0];
}

static size_t chart_texel(const Chart *chart, int x, int y)
{
    return (size_t)(chart->corner[1] + y) * WIDTH + (size_t)(chart->corner[0] + x);
}

/* The light of the lamps on every texel. */
static double *direct_light(const Bake *bake)
{
    double *out = mem((size_t)3 * WIDTH * bake->height, sizeof *out);
    for (size_t i = 0; i < bake->chart_count; i++) {
        const Chart *chart = &bake->charts[i];
        Vec flat = vec_cross(chart->axes[0], chart->axes[1]);
        for (int at = 0; at < chart->size[0] * chart->size[1]; at++) {
            Vec normal, place = surface_at(bake, chart, at % chart->size[0], at / chart->size[0], &normal);
            double *texel = out + 3 * chart_texel(chart, at % chart->size[0], at / chart->size[0]);
            for (size_t n = 0; n < bake->scene.lamp_count; n++) {
                const Lamp *lamp = &bake->scene.lamps[n];
                double light = lamp_light(bake, lamp, place, normal, flat);
                for (int k = 0; light != 0 && k < 3; k++) {
                    texel[k] += light * lamp->colour.v[k];
                }
            }
        }
    }
    return out;
}

/* The coarse places of a row. A small row has one in its middle. */
static Ints coarse_places(int size)
{
    Ints out = {0};
    if (size <= COARSE) {
        PUSH(&out, size / 2);
        return out;
    }
    int steps = (size - 1 + COARSE - 1) / COARSE;
    for (int i = 0; i <= steps; i++) {
        PUSH(&out, i * (size - 1) / steps);
    }
    return out;
}

/* What the rays of one coarse place meet. */
typedef struct {
    double open; /* how open the place is */
    size_t *texels;
    int *materials;
    size_t count;
} Gathered;

static Gathered gather_at(const Bake *bake, const Chart *chart, int x, int y)
{
    size_t rays = bake->settings->rays;
    Gathered out = {.texels = mem(rays, sizeof *out.texels), .materials = mem(rays, sizeof *out.materials)};
    Vec normal, axes[2], place = surface_at(bake, chart, x, y, &normal);
    turned_axes(normal, (unsigned)(5 * (x / COARSE) + 3 * (y / COARSE)) % 16, axes);
    for (size_t i = 0; i < rays; i++) {
        const double *d = bake->directions[i].v;
        Vec way;
        for (int k = 0; k < 3; k++) {
            way.v[k] = d[0] * axes[0].v[k] + d[1] * axes[1].v[k] + d[2] * normal.v[k];
        }
        Hit hit;
        if (!tracer_hit(bake->tracer, place, way, FAR, false, &hit)) {
            out.open += 1;
            continue;
        }
        out.open += fmin(hit.distance / bake->settings->reach, 1);
        out.texels[out.count] = texel_of(bake, hit.face, hit.u, hit.v);
        out.materials[out.count++] = bake->faces.items[hit.face].material;
    }
    out.open /= (double)rays;
    return out;
}

/* The two coarse places around a texel, and how far it lies from the first to the second. */
static void between(const Ints *places, int at, size_t near[static 2], double *part)
{
    near[0] = near[1] = 0;
    *part = 0;
    if (places->count == 1) {
        return;
    }
    size_t i = 0;
    while (i + 2 < places->count && places->items[i + 1] <= at) {
        i++;
    }
    near[0] = i;
    near[1] = i + 1;
    *part = (double)(at - places->items[i]) / (places->items[i + 1] - places->items[i]);
}

/* Adds the values of the coarse places of a chart, blended over its texels. */
static void spread(const Chart *chart, const Vec *values, double *out)
{
    Ints columns = coarse_places(chart->size[0]), rows = coarse_places(chart->size[1]);
    for (int y = 0; y < chart->size[1]; y++) {
        size_t row[2], column[2];
        double down, along;
        between(&rows, y, row, &down);
        for (int x = 0; x < chart->size[0]; x++) {
            between(&columns, x, column, &along);
            const double weights[] = {(1 - along) * (1 - down), along * (1 - down), (1 - along) * down, along * down};
            for (int k = 0; k < 3; k++) {
                double parts[4];
                for (size_t c = 0; c < 4; c++) {
                    parts[c] = weights[c] * values[row[c / 2] * columns.count + column[c % 2]].v[k];
                }
                out[3 * chart_texel(chart, x, y) + (size_t)k] += total(parts, 4);
            }
        }
    }
}

/* The lamps, then what surfaces give back, then the weak light from all sides. */
static const double *all_light(const Bake *bake)
{
    const Settings *settings = bake->settings;
    const double *lamps = direct_light(bake), *light = lamps;
    size_t size = (size_t)3 * WIDTH * bake->height;
    Gathered **gathered = (Gathered **)mem(bake->chart_count, sizeof *gathered);
    size_t *counts = mem(bake->chart_count, sizeof *counts);
    for (size_t i = 0; i < bake->chart_count; i++) {
        const Chart *chart = &bake->charts[i];
        Ints columns = coarse_places(chart->size[0]), rows = coarse_places(chart->size[1]);
        counts[i] = columns.count * rows.count;
        gathered[i] = mem(counts[i], sizeof **gathered);
        for (size_t p = 0; p < counts[i]; p++) {
            gathered[i][p] = gather_at(bake, chart, columns.items[p % columns.count], rows.items[p / columns.count]);
        }
    }
    for (size_t bounce = 0; bounce <= settings->bounces; bounce++) {
        /* Each round starts from the lamps again and adds what the light of the round before gives back. */
        double *after = mem(size, sizeof *after);
        memcpy(after, lamps, size * sizeof *after);
        for (size_t i = 0; i < bake->chart_count; i++) {
            Vec *values = mem(counts[i], sizeof *values);
            for (size_t p = 0; p < counts[i]; p++) {
                const Gathered *place = &gathered[i][p];
                values[p] = (Vec){{place->open * settings->ambient.v[0], place->open * settings->ambient.v[1],
                                   place->open * settings->ambient.v[2]}};
                for (size_t n = 0; bounce && n < place->count; n++) {
                    const Vec *albedo = &bake->scene.materials[place->materials[n]].albedo;
                    for (size_t k = 0; k < 3; k++) {
                        values[p].v[k] += light[3 * place->texels[n] + k] * albedo->v[k] / (double)settings->rays;
                    }
                }
            }
            spread(&bake->charts[i], values, after);
        }
        light = after;
    }
    return light;
}

/* Dark light stays as it is, and bright light nears 1 and never gets there. */
static double shoulder(double value) { return value / (1 + value); }

/* Light at places of the level with the surface that each stands for. */
typedef struct {
    Doubles light, weights;
    double target; /* the mean brightness that the source gives the level */
} Measured;

static double mean_brightness(const Measured *measured, double *scratch, double exposure)
{
    for (size_t i = 0; i < measured->weights.count; i++) {
        double parts[3];
        for (size_t k = 0; k < 3; k++) {
            parts[k] = LUMA[k] * pow(shoulder(exposure * measured->light.items[3 * i + k]), 0.5);
        }
        scratch[i] = measured->weights.items[i] * total(parts, 3);
    }
    return total(scratch, measured->weights.count) / total(measured->weights.items, measured->weights.count);
}

/* The exposure at which the weighted mean brightness is the target. */
static double find_exposure(const Measured *measured)
{
    double *scratch = mem(measured->weights.count, sizeof *scratch), low = 0, high = 1;
    bool lit = false;
    for (size_t i = 0; i < measured->light.count; i++) {
        lit = lit || measured->light.items[i] != 0;
    }
    NEED(measured->target > 0 && measured->target < 1 && lit, "no exposure gives the level a mean brightness of %g", measured->target);
    while (mean_brightness(measured, scratch, high) < measured->target) {
        low = high;
        high = 2 * high;
        NEED(high <= 1e9, "the lamps reach too little of the level to give it the brightness of its source");
    }
    for (int i = 0; i < HALVINGS; i++) {
        double middle = (low + high) / 2;
        *(mean_brightness(measured, scratch, middle) < measured->target ? &low : &high) = middle;
    }
    return (low + high) / 2;
}

/* How bright the source draws a surface: the ambient colour and its directional lights. */
static double source_brightness(const Json *rig, Vec normal)
{
    double rgb[3], parts[3];
    json_numbers(json_get(rig, "ambient"), rgb, 3);
    const Json *lights = json_get(rig, "lights");
    for (size_t i = 0; i < lights->count; i++) {
        const Json *light = lights->items[i];
        double way[3], colour[3];
        NEED(!strcmp(json_get_text(light, "type"), "directional"), "the light of the cartridge is no directional one");
        json_numbers(json_get(light, "direction"), way, 3);
        json_numbers(json_get(light, "color"), colour, 3);
        double facing = -total((double[]){normal.v[0] * way[0], normal.v[1] * way[1], normal.v[2] * way[2]}, 3);
        for (int k = 0; facing > 0 && k < 3; k++) {
            rgb[k] += facing * json_get_number(light, "intensity") * colour[k];
        }
    }
    for (int k = 0; k < 3; k++) {
        parts[k] = LUMA[k] * fmin(rgb[k], 1);
    }
    return total(parts, 3);
}

static Measured measure(const Bake *bake, const double *light, const Json *rig)
{
    Measured out = {0};
    double all = 0;
    for (size_t i = 0; i < bake->faces.count; i++) {
        const SceneFace *face = &bake->faces.items[i];
        Vec cross = triangle_normal(face->corner);
        double area = pow(vec_dot(cross, cross), 0.5);
        if (area < 1e-9) {
            continue;
        }
        int steps = (int)pow(area, 0.5) + 1;
        steps = steps > STEPS ? STEPS : steps;
        for (int a = 0; a < steps; a++) {
            for (int b = 0; b < steps - a; b++) {
                size_t texel = texel_of(bake, i, (a + 1 / 3.0) / steps, (b + 1 / 3.0) / steps);
                for (size_t k = 0; k < 3; k++) {
                    PUSH(&out.light, light[3 * texel + k]);
                }
                PUSH(&out.weights, 2 * area / (steps * (steps + 1)));
            }
        }
        const Vec *n = face->normal;
        Vec normal = {{n[0].v[0] + n[1].v[0] + n[2].v[0], n[0].v[1] + n[1].v[1] + n[2].v[1], n[0].v[2] + n[1].v[2] + n[2].v[2]}};
        out.target += area * source_brightness(rig, unit_vec(normal));
        all += area;
    }
    out.target /= all;
    return out;
}

static Bytes light_image(const Bake *bake, const double *light, double exposure)
{
    uint8_t *pixels = mem(WIDTH * bake->height, 4);
    for (size_t i = 0; i < (size_t)4 * WIDTH * bake->height; i++) {
        pixels[i] = i % 4 == 3 ? 255 : (uint8_t)lround(255 * pow(shoulder(exposure * light[i / 4 * 3 + i % 4]), 0.5));
    }
    return png_write(WIDTH, bake->height, pixels);
}

static Bytes light_corners(const Bake *bake)
{
    Buffer out = {0};
    put_text(&out, "MTLU");
    put_le32(&out, 1);
    put_le32(&out, (uint32_t)(3 * bake->faces.count));
    for (size_t i = 0; i < 3 * bake->faces.count; i++) {
        const Chart *chart = &bake->charts[bake->chart_of[i / 3]];
        for (int k = 0; k < 2; k++) {
            double at = (vec_dot(bake->faces.items[i / 3].corner[i % 3], chart->axes[k]) - chart->low[k]) * chart->scale[k];
            put_f32(&out, (chart->corner[k] + at + 0.5) / (k ? (double)bake->height : WIDTH));
        }
    }
    return bytes_of(&out);
}

/* The lamps of the bake at the places of the shadow lamps of the live rig. */
static Lamp *read_lamps(const Json *look, const Json *rigs, size_t *count)
{
    const Json *lights = json_get(json_get(rigs, "dynamic"), "lights"), *strengths = json_get(look, "intensities");
    Lamp *out = mem(strengths->count, sizeof *out);
    *count = 0;
    for (size_t i = 0; i < lights->count; i++) {
        const Json *light = lights->items[i];
        if (strcmp(json_get_text(light, "type"), "point") != 0 || !json_get(light, "shadow")->truth) {
            continue;
        }
        NEED(*count < strengths->count, "the level has more lamps than the bake gives intensities");
        Lamp *lamp = &out[*count];
        json_numbers(json_get(light, "position"), lamp->at.v, 3);
        json_numbers(json_get(look, "color"), lamp->colour.v, 3);
        lamp->intensity = json_number(strengths->items[(*count)++]);
        lamp->radius = json_get_number(look, "radius");
        lamp->range = json_get_number(look, "range");
        NEED(lamp->radius > 0 && lamp->range > 0, "the bake needs lamps with a range and a radius");
    }
    NEED(*count == strengths->count, "the level has %zu lamps and the bake gives %zu intensities", *count, strengths->count);
    return out;
}

void light_bake_add(Pack *pack, const LevelFiles *files, const Json *spec, const Json *rigs, Json *sources)
{
    schema_check(spec, schema_load("light-bake"), "bake");
    Settings settings = {.texels_per_metre = json_get_number(spec, "texels_per_metre"), .reach = json_get_number(spec, "reach"),
                         .rays = (size_t)json_get_int(spec, "rays"), .bounces = (size_t)json_get_int(spec, "bounces")};
    json_numbers(json_get(spec, "ambient"), settings.ambient.v, 3);
    NEED(settings.texels_per_metre > 0 && settings.reach > 0, "the bake needs a density and a reach");
    size_t lamp_count;
    const Lamp *lamps = read_lamps(json_get(spec, "lamps"), rigs, &lamp_count);
    Bake bake = {.settings = &settings, .scene = scene_read(pack, text("%s/level.glb", files->base), files->level, lamps, lamp_count)};
    bake.faces = scene_faces(&bake.scene);
    bake.tracer = tracer_open(&bake.scene, &bake.faces);
    bake.directions = hemisphere(settings.rays);
    make_charts(&bake);
    const double *light = all_light(&bake);
    Measured measured = measure(&bake, light, json_get(rigs, "authentic"));
    double exposure = find_exposure(&measured);
    const char *level = strrchr(files->base, '/') + 1, *image = text("textures/%s/%s_lightmap.png", pack->id, level);
    const char *geometry = text("%s/light_scene.bin", files->base), *corners = text("%s/lightmap.bin", files->base);
    Json *map = JSON_NEW({"image", json_text(image)}, {"corners", json_text(corners)}, {"width", json_int(WIDTH)},
                         {"height", json_int((int64_t)bake.height)}, {"texels_per_metre", json_get(spec, "texels_per_metre")},
                         {"exposure", json_float(rounded(exposure, 6))}, {"brightness", json_float(rounded(measured.target, 6))});
    Json *document = JSON_NEW({"schema", json_text("motech.light-scene/1")}, {"geometry", json_text(geometry)},
                              {"materials", scene_materials(&bake.scene)}, {"lamps", scene_lamps(&bake.scene)},
                              {"ambient", json_get(spec, "ambient")}, {"lightmap", map});
    pack_add(pack, geometry, scene_write(&bake.scene), sources);
    pack_add(pack, corners, light_corners(&bake), sources);
    pack_add(pack, image, light_image(&bake, light, exposure), sources);
    pack_add(pack, text("%s/light_scene.json", files->base), json_write(document, false), sources);
}
