#include "core/rays.h"

#include <math.h>
#include <stdlib.h>

#include "core/collision.h"
#include "core/number.h"

enum { LEAF = 4, DEEPEST = 128 }; /* the most triangles in one leaf, and the most open boxes */
static const double FAR = 1e30, SMALLEST = 1e-12;

Vec unit_vec(Vec v)
{
    double length = pow(vec_dot(v, v), 0.5);
    return length > SMALLEST ? (Vec){{v.v[0] / length, v.v[1] / length, v.v[2] / length}} : (Vec){0};
}

static Vec row_apply(const double *row, const double *at, double last)
{
    Vec out;
    for (int r = 0; r < 3; r++) {
        out.v[r] = row[4 * r] * at[0] + row[4 * r + 1] * at[1] + row[4 * r + 2] * at[2];
        out.v[r] += last != 0 ? row[4 * r + 3] : 0;
    }
    return out;
}

SceneFaces scene_faces(const Scene *scene)
{
    SceneFaces out = {0};
    for (size_t i = 0; i < scene->instance_count; i++) {
        const double *m = scene->instances[i].matrix;
        const SceneMesh *mesh = &scene->meshes[scene->instances[i].mesh];
        double cofactors[12] = {0}; /* a normal turns by them, so an uneven scale keeps it right */
        for (int k = 0; k < 9; k++) {
            int r = k / 3, c = k % 3, r1 = (r + 1) % 3, r2 = (r + 2) % 3, c1 = (c + 1) % 3, c2 = (c + 2) % 3;
            cofactors[4 * r + c] = m[4 * r1 + c1] * m[4 * r2 + c2] - m[4 * r1 + c2] * m[4 * r2 + c1];
        }
        for (size_t t = mesh->first_triangle; t < mesh->first_triangle + mesh->triangles; t++) {
            SceneFace face = {.material = scene->materials_of[t], .instance = (int)i,
                              .moving = scene->instances[i].flags & SCENE_MOVING};
            for (int k = 0; k < 3; k++) {
                size_t vertex = mesh->first_vertex + (size_t)scene->indices[3 * t + (size_t)k];
                face.corner[k] = row_apply(m, scene->positions + 3 * vertex, 1);
                face.normal[k] = unit_vec(row_apply(cofactors, scene->normals + 3 * vertex, 0));
                memcpy(face.uv[k], scene->coordinates + 2 * vertex, sizeof face.uv[k]);
            }
            PUSH(&out, face);
        }
    }
    return out;
}

typedef struct {
    Vec low, high;
} Box;

typedef struct {
    Box box;
    size_t face;
    double key;
} Entry;

/* A pair of children. A child below zero is a leaf. */
typedef struct {
    Box box[2];
    long child[2];
} Node;

typedef struct {
    Vec corner, first, second; /* the corner and the two sides from it */
    size_t face;
} Row;

struct Tracer {
    const Scene *scene;
    const SceneFaces *faces;
    struct {
        Node *items;
        size_t count, room;
    } nodes;
    struct {
        Row *items;
        size_t count, room;
    } rows;
    long root;
    bool empty;
};

static int by_middle(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    if (x->key != y->key) {
        return x->key < y->key ? -1 : 1;
    }
    return x->face < y->face ? -1 : 1;
}

/* Halves the triangles along the axis on which their middles lie furthest apart. Answers the number of a node, or the first row of a leaf
 * and its count in one number below zero. */
static long split(Tracer *tracer, Entry *entries, size_t count)
{
    if (count <= LEAF) {
        size_t first = tracer->rows.count;
        for (size_t i = 0; i < count; i++) {
            const Vec *c = tracer->faces->items[entries[i].face].corner;
            PUSH(&tracer->rows, (Row){c[0], vec_minus(c[1], c[0]), vec_minus(c[2], c[0]), entries[i].face});
        }
        return -(long)(first * (LEAF + 1) + count) - 1;
    }
    int axis = 0;
    double widest = -1;
    for (int k = 0; k < 3; k++) {
        double least = INFINITY, most = -INFINITY;
        for (size_t i = 0; i < count; i++) {
            double middle = entries[i].box.low.v[k] + entries[i].box.high.v[k];
            least = fmin(least, middle);
            most = fmax(most, middle);
        }
        if (most - least > widest) {
            widest = most - least;
            axis = k;
        }
    }
    for (size_t i = 0; i < count; i++) {
        entries[i].key = entries[i].box.low.v[axis] + entries[i].box.high.v[axis];
    }
    qsort(entries, count, sizeof *entries, by_middle);
    Node node;
    for (size_t side = 0; side < 2; side++) {
        Entry *part = side ? entries + count / 2 : entries;
        size_t size = side ? count - count / 2 : count / 2;
        Box box = part[0].box;
        for (size_t i = 1; i < size; i++) {
            for (int k = 0; k < 3; k++) {
                box.low.v[k] = fmin(box.low.v[k], part[i].box.low.v[k]);
                box.high.v[k] = fmax(box.high.v[k], part[i].box.high.v[k]);
            }
        }
        node.box[side] = box;
        node.child[side] = split(tracer, part, size);
    }
    PUSH(&tracer->nodes, node);
    return (long)tracer->nodes.count - 1;
}

Tracer *tracer_open(const Scene *scene, const SceneFaces *faces)
{
    Tracer *out = mem(1, sizeof *out);
    out->scene = scene;
    out->faces = faces;
    Entry *entries = mem(faces->count, sizeof *entries);
    size_t count = 0;
    for (size_t i = 0; i < faces->count; i++) {
        const SceneFace *face = &faces->items[i];
        Vec normal = triangle_normal(face->corner);
        if (face->moving || vec_dot(normal, normal) < SMALLEST) {
            continue;
        }
        Entry *entry = &entries[count++];
        entry->face = i;
        entry->box = (Box){face->corner[0], face->corner[0]};
        for (int k = 3; k < 9; k++) {
            entry->box.low.v[k % 3] = fmin(entry->box.low.v[k % 3], face->corner[k / 3].v[k % 3]);
            entry->box.high.v[k % 3] = fmax(entry->box.high.v[k % 3], face->corner[k / 3].v[k % 3]);
        }
    }
    out->empty = !count;
    out->root = count ? split(out, entries, count) : 0;
    return out;
}

/* Whether the ray goes through a hole of the picture. */
static bool passes(const Tracer *tracer, size_t number, double u, double v)
{
    const SceneFace *face = &tracer->faces->items[number];
    const Material *material = &tracer->scene->materials[face->material];
    if (!material->cutout) {
        return false;
    }
    double at[2];
    for (int k = 0; k < 2; k++) {
        at[k] = face->uv[0][k] + (face->uv[1][k] - face->uv[0][k]) * u + (face->uv[2][k] - face->uv[0][k]) * v;
    }
    if (material->mirror && modulo(floor(at[0]), 2) != 0) {
        at[0] = 1 - modulo(at[0], 1);
    }
    size_t width = material->picture.width, height = material->picture.height;
    size_t x = (size_t)(modulo(at[0], 1) * (double)width) % width, y = (size_t)(modulo(at[1], 1) * (double)height) % height;
    return material->picture.rgba[4 * (y * width + x) + 3] < 128;
}

/* Where the ray enters a box. False when it misses the box or finds it further away than the best hit. */
static bool enters(const Box *box, Vec origin, Vec inverse, double best, double *near)
{
    double in = 0, out = 0;
    for (int k = 0; k < 3; k++) {
        double a = (box->low.v[k] - origin.v[k]) * inverse.v[k], b = (box->high.v[k] - origin.v[k]) * inverse.v[k];
        double first = a > b ? b : a, last = a > b ? a : b;
        in = !k || first > in ? first : in;
        out = !k || last < out ? last : out;
    }
    *near = in;
    return in <= out && out >= 0 && in < best;
}

bool tracer_hit(const Tracer *tracer, Vec origin, Vec way, double reach, bool any, Hit *hit)
{
    if (tracer->empty) {
        return false;
    }
    Vec inverse;
    for (int k = 0; k < 3; k++) {
        inverse.v[k] = way.v[k] != 0 ? 1 / way.v[k] : FAR;
    }
    long stack[DEEPEST] = {tracer->root};
    size_t open = 1;
    bool found = false;
    double best = reach;
    while (open) {
        long at = stack[--open];
        if (at < 0) {
            size_t packed = (size_t)(-at - 1), first = packed / (LEAF + 1), count = packed % (LEAF + 1);
            for (size_t i = first; i < first + count; i++) {
                const Row *row = &tracer->rows.items[i];
                Vec p = vec_cross(way, row->second);
                double size = vec_dot(row->first, p);
                if (size > -SMALLEST && size < SMALLEST) {
                    continue;
                }
                Vec s = vec_minus(origin, row->corner), q = vec_cross(s, row->first);
                double u = vec_dot(s, p) / size, v = vec_dot(way, q) / size, t = vec_dot(row->second, q) / size;
                if (u < 0 || u > 1 || v < 0 || u + v > 1 || t <= 0 || t >= best || passes(tracer, row->face, u, v)) {
                    continue;
                }
                best = t;
                *hit = (Hit){t, u, v, row->face};
                found = true;
                if (any) {
                    return true;
                }
            }
            continue;
        }
        const Node *node = &tracer->nodes.items[at];
        double left, right;
        bool in_left = enters(&node->box[0], origin, inverse, best, &left);
        bool in_right = enters(&node->box[1], origin, inverse, best, &right);
        NEED(open + 2 <= DEEPEST, "the tree of the light scene is too deep");
        bool left_last = left <= right; /* the nearer child goes last on the stack, so it is opened first */
        if (in_left && !left_last) {
            stack[open++] = node->child[0];
        }
        if (in_right) {
            stack[open++] = node->child[1];
        }
        if (in_left && left_last) {
            stack[open++] = node->child[0];
        }
    }
    return found;
}
