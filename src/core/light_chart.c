#include "core/light_chart.h"

#include <math.h>
#include <stdlib.h>

#include "core/collision.h"
#include "core/number.h"

enum { HIGHEST = 4096 };          /* texels of a column of the image */
static const double FLAT = 0.999; /* the least cosine between two triangles of one chart */
static const double LIFT = 0.01;  /* metres from the surface at which a ray starts, so it does not hit its own triangle */
static const double NUDGE = 0.01; /* metres from the border of a triangle at which a ray starts */
static const double FAR = 1e30;

/* An edge of a triangle, its ends in order. */
typedef struct {
    int piece;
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
    if (a->piece != b->piece) {
        return a->piece < b->piece ? -1 : 1;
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

/* Joins the triangles of one piece over shared edges where they lie in one plane. Answers for each its group, named by its first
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
        edges[i] = (Edge){face->piece, {turned ? b : a, turned ? a : b}, (int)(i / 3)};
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
    if (!chosen) { /* every corner of the chart is one point, as in a scaled down model: it draws nothing, so any axes do */
        chart->axes[0] = (Vec){{1, 0, 0}};
        chart->axes[1] = (Vec){{0, 0, 1}};
    }
}

static thread_local const Chart *sorted_charts; /* of the sort at hand */

static int by_size(const void *a, const void *b)
{
    const int *x = a, *y = b;
    const Chart *p = &sorted_charts[*x], *q = &sorted_charts[*y];
    if (p->size[1] != q->size[1]) {
        return q->size[1] - p->size[1];
    }
    return p->size[0] != q->size[0] ? q->size[0] - p->size[0] : *x - *y;
}

/* Sets the axes of a chart, its size in texels and the corners of its members. */
static void measure(Chart *chart, const SceneFaces *faces, double density)
{
    set_axes(chart, faces);
    chart->normal = vec_cross(chart->axes[0], chart->axes[1]);
    for (int k = 0; k < 2; k++) {
        double high;
        extent(faces, &chart->members, chart->axes[k], &chart->low[k], &high);
        double wide = high - chart->low[k];
        NEED(wide * density < HIGHEST, "a wall of %.0f metres does not fit the light image", wide);
        chart->size[k] = (int)(wide * density) + 2;
        chart->scale[k] = wide > 1e-6 ? (chart->size[k] - 1) / wide : 0;
    }
    NEED(chart->size[0] <= LIGHT_WIDTH, "a wall of the level does not fit the light image");
    chart->planes = mem(chart->members.count, sizeof *chart->planes);
    for (size_t m = 0; m < 3 * chart->members.count; m++) {
        Vec at = faces->items[chart->members.items[m / 3]].corner[m % 3];
        chart->planes[m / 3][m % 3] = (Point){vec_dot(at, chart->axes[0]), vec_dot(at, chart->axes[1])};
    }
}

/* Lays the charts in rows, the tallest first. A chart has a texel in the middle of its border on each side, so the renderer may blend
 * neighbours and never reads another chart. */
static size_t lay(Chart *charts, size_t count)
{
    int *order = mem(count, sizeof *order);
    for (size_t i = 0; i < count; i++) {
        order[i] = (int)i;
    }
    sorted_charts = charts;
    qsort(order, count, sizeof *order, by_size);
    int x = 0, y = 0, row = 0;
    for (size_t i = 0; i < count; i++) {
        Chart *chart = &charts[order[i]];
        if (x + chart->size[0] > LIGHT_WIDTH) {
            x = 0;
            y += row;
            row = 0;
        }
        chart->corner[0] = x;
        chart->corner[1] = y;
        x += chart->size[0];
        row = chart->size[1] > row ? chart->size[1] : row;
    }
    NEED(y + row <= HIGHEST, "the light image would be %d texels high", y + row);
    return (size_t)y + (size_t)row;
}

Charts charts_make(const SceneFaces *faces, double density)
{
    const int *group = group_faces(faces);
    Charts out = {.faces = faces, .items = mem(faces->count, sizeof *out.items), .of = mem(faces->count, sizeof *out.of),
                  .where = mem(faces->count, sizeof *out.where)};
    for (size_t i = 0; i < faces->count; i++) {
        out.of[i] = group[i] == (int)i ? out.count++ : out.of[group[i]];
        PUSH(&out.items[out.of[i]].members, (int)i);
    }
    NEED(out.count, "the level draws nothing that light could fall on");
    for (size_t i = 0; i < out.count; i++) {
        measure(&out.items[i], faces, density);
    }
    out.height = lay(out.items, out.count);
    for (size_t i = 0; i < 3 * faces->count; i++) {
        const Chart *chart = &out.items[out.of[i / 3]];
        Vec at = faces->items[i / 3].corner[i % 3];
        out.where[i / 3][i % 3] = (Point){(vec_dot(at, chart->axes[0]) - chart->low[0]) * chart->scale[0],
                                          (vec_dot(at, chart->axes[1]) - chart->low[1]) * chart->scale[1]};
    }
    return out;
}

static double squared(double value) { return value * value; }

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
        double away = squared(a.u + (b.u - a.u) * part - u) + squared(a.v + (b.v - a.v) * part - v);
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

static Point plane_point(const Chart *chart, double x, double y)
{
    return (Point){chart->low[0] + (chart->scale[0] != 0 ? x / chart->scale[0] : 0),
                   chart->low[1] + (chart->scale[1] != 0 ? y / chart->scale[1] : 0)};
}

int chart_member(const Chart *chart, double x, double y, double weights[static 3])
{
    Point at = plane_point(chart, x, y);
    double best = FAR;
    int member = chart->members.items[0];
    weights[0] = 1;
    weights[1] = weights[2] = 0;
    for (size_t i = 0; i < chart->members.count && best > 0; i++) {
        double have[3], away = nearest(at.u, at.v, chart->planes[i], have);
        if (away < best) {
            best = away;
            memcpy(weights, have, sizeof have);
            member = chart->members.items[i];
        }
    }
    return member;
}

Vec chart_surface(const Charts *charts, const Chart *chart, double x, double y, Vec *normal)
{
    double weights[3];
    const SceneFace *face = &charts->faces->items[chart_member(chart, x, y, weights)];
    /* A step to the middle, so a ray from a border does not start in the wall that meets it there. It has one length for every triangle: a
     * part of the way would be longer on a large one, and two parts of one floor would show a shadow at two places. */
    static const double middle[3] = {1 / 3.0, 1 / 3.0, 1 / 3.0};
    Vec way = vec_minus(weighed(face->corner, weights), weighed(face->corner, middle));
    double away = sqrt(vec_dot(way, way)), part = away > NUDGE ? NUDGE / away : 1;
    for (int k = 0; k < 3; k++) {
        weights[k] = (1 - part) * weights[k] + part / 3;
    }
    Vec flat = unit_vec(triangle_normal(face->corner)), smooth = unit_vec(weighed(face->normal, weights));
    *normal = vec_dot(smooth, flat) <= 0 ? flat : smooth;
    return vec_add(weighed(face->corner, weights), vec_scaled(flat, LIFT));
}

Vec chart_plane(const Charts *charts, const Chart *chart, int x, int y)
{
    Point at = plane_point(chart, x, y);
    double away = vec_dot(charts->faces->items[chart->members.items[0]].corner[0], chart->normal);
    return along_axes(chart->axes, chart->normal, at.u, at.v, away);
}

size_t charts_texel(const Charts *charts, size_t face, double u, double v)
{
    const Chart *chart = &charts->items[charts->of[face]];
    const Point *c = charts->where[face];
    int x = (int)(c[0].u + (c[1].u - c[0].u) * u + (c[2].u - c[0].u) * v + 0.5);
    int y = (int)(c[0].v + (c[1].v - c[0].v) * u + (c[2].v - c[0].v) * v + 0.5);
    x = x > chart->size[0] - 1 ? chart->size[0] - 1 : x;
    y = y > chart->size[1] - 1 ? chart->size[1] - 1 : y;
    return chart_texel(chart, x < 0 ? 0 : x, y < 0 ? 0 : y);
}

Point *charts_corners(const Charts *charts)
{
    Point *out = mem(3 * charts->faces->count, sizeof *out);
    for (size_t i = 0; i < 3 * charts->faces->count; i++) {
        const Chart *chart = &charts->items[charts->of[i / 3]];
        Point at = charts->where[i / 3][i % 3];
        out[i] = (Point){(chart->corner[0] + at.u + 0.5) / LIGHT_WIDTH, (chart->corner[1] + at.v + 0.5) / (double)charts->height};
    }
    return out;
}

double halton(unsigned index, unsigned base)
{
    double out = 0, part = 1;
    for (; index; index /= base) {
        part /= base;
        out += part * (index % base);
    }
    return out;
}

/* The points of a Halton sequence that fall in the unit disc are lifted onto the ball. */
Vec *hemisphere(size_t count)
{
    Vec *out = mem(count, sizeof *out);
    size_t made = 0;
    for (unsigned index = 1; made < count; index++) {
        double x = 2 * halton(index, 2) - 1, y = 2 * halton(index, 3) - 1, left = 1 - x * x - y * y;
        if (left > 0) {
            out[made++] = (Vec){{x, y, sqrt(left)}};
        }
    }
    return out;
}

void turned_axes(Vec normal, unsigned turn, Vec out[static 2])
{
    double x = normal.v[0], y = normal.v[1], z = normal.v[2], sign = z >= 0 ? 1 : -1, a = -1 / (sign + z), b = x * y * a;
    Vec p = {{1 + sign * x * x * a, sign * b, -sign * x}}, q = {{b, sign + y * y * a, -y}};
    double s = 2 * halton(turn + 1, 2) - 1, c = 2 * halton(turn + 1, 3) - 1, length = sqrt(s * s + c * c);
    s = length != 0 ? s / length : 0;
    c = length != 0 ? c / length : 1;
    for (int k = 0; k < 3; k++) {
        out[0].v[k] = c * p.v[k] + s * q.v[k];
        out[1].v[k] = c * q.v[k] - s * p.v[k];
    }
}

Ints coarse_places(int size)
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

/* The two coarse places around a texel, and how far it lies from the first to the second. */
static void between(const Ints *places, int at, size_t near[static 2], double *part)
{
    near[0] = near[1] = 0;
    *part = 0;
    if (places->count < 2) {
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

void chart_spread(const Chart *chart, const Vec *values, double *image)
{
    Ints columns = coarse_places(chart->size[0]), rows = coarse_places(chart->size[1]);
    for (int y = 0; y < chart->size[1]; y++) {
        size_t row[2], column[2];
        double down, along;
        between(&rows, y, row, &down);
        for (int x = 0; x < chart->size[0]; x++) {
            between(&columns, x, column, &along);
            const double weights[] = {(1 - along) * (1 - down), along * (1 - down), (1 - along) * down, along * down};
            double *texel = image + 3 * chart_texel(chart, x, y);
            for (size_t c = 0; c < 4; c++) {
                const Vec *value = &values[row[c / 2] * columns.count + column[c % 2]];
                for (int k = 0; k < 3; k++) {
                    texel[k] += weights[c] * value->v[k];
                }
            }
        }
    }
}
