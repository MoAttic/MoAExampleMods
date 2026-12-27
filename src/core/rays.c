#include "core/rays.h"

#include <math.h>
#include <stdlib.h>

#include "core/collision.h"
#include "core/number.h"

enum {
    WIDE = 4,     /* boxes of a node, and triangles of a leaf */
    BINS = 16,    /* places along an axis at which a split is tried */
    DEEPEST = 32, /* nodes above one that is split in halves, so the tree has an end */
    OPEN = 256,   /* the most open boxes of one ray */
    SOLID = 128,  /* the least alpha of a solid pixel */
};
static const double FAR = 1e30, SMALLEST = 1e-12;
static const double SLACK = 2e-6;      /* how much larger a box is than what it holds, as a part of the largest coordinate */
static const float ROUNDING = 1.000001F; /* what a narrow number may have lost */

/* A child above 0 is a node, one below 0 is the leaf -child - 1, and 0 is none. */
typedef struct {
    float side[2][3][WIDE]; /* the low and the high side of each box */
    int child[WIDE];
} Node;

/* A lane without a triangle has no sides, so no ray meets it. */
typedef struct {
    double corner[3][WIDE], first[3][WIDE], second[3][WIDE]; /* the corner and the two sides from it */
    size_t face[WIDE];
} Leaf;

struct Tracer {
    const Scene *scene;
    Node *nodes;
    Leaf *leaves;
    size_t node_count, leaf_count;
    double slack;
    int root;
    bool empty;
};

typedef struct {
    Vec low, high;
} Box;

typedef struct {
    Box box;
    double key;
    size_t face;
} Entry;

typedef struct {
    Entry *items;
    size_t count;
} Range;

static const Box NOTHING = {{{INFINITY, INFINITY, INFINITY}}, {{-INFINITY, -INFINITY, -INFINITY}}};

static Box around(Box a, Box b)
{
    for (int k = 0; k < 3; k++) {
        a.low.v[k] = fmin(a.low.v[k], b.low.v[k]);
        a.high.v[k] = fmax(a.high.v[k], b.high.v[k]);
    }
    return a;
}

static Box box_of(Range range)
{
    Box out = NOTHING;
    for (size_t i = 0; i < range.count; i++) {
        out = around(out, range.items[i].box);
    }
    return out;
}

static double middle(const Entry *entry, int axis) { return entry->box.low.v[axis] + entry->box.high.v[axis]; }

/* What a ray pays for a box: its surface times the leaves in it. */
static double price(Box box, size_t count)
{
    if (!count) {
        return 0;
    }
    Vec size = vec_minus(box.high, box.low);
    size_t leaves = (count + WIDE - 1) / WIDE;
    return (size.v[0] * size.v[1] + size.v[1] * size.v[2] + size.v[2] * size.v[0]) * (double)leaves;
}

typedef struct {
    double low, wide, cost;
    int axis, bin; /* the last bin of the first part */
} Split;

static int bin_of(const Entry *entry, const Split *split)
{
    int bin = (int)((middle(entry, split->axis) - split->low) / split->wide * BINS);
    return bin < BINS ? bin : BINS - 1;
}

/* Tries every place between two bins of one axis. */
static void try_axis(Range range, int axis, Split *best)
{
    double low = INFINITY, high = -INFINITY;
    for (size_t i = 0; i < range.count; i++) {
        low = fmin(low, middle(&range.items[i], axis));
        high = fmax(high, middle(&range.items[i], axis));
    }
    Split split = {.low = low, .wide = high - low, .axis = axis};
    if (split.wide <= 0) {
        return;
    }
    Box boxes[BINS], after[BINS];
    size_t counts[BINS] = {0}, left = 0;
    for (int b = 0; b < BINS; b++) {
        boxes[b] = NOTHING;
    }
    for (size_t i = 0; i < range.count; i++) {
        int b = bin_of(&range.items[i], &split);
        boxes[b] = around(boxes[b], range.items[i].box);
        counts[b]++;
    }
    after[BINS - 1] = boxes[BINS - 1];
    for (int b = BINS - 1; b-- > 0;) {
        after[b] = around(boxes[b], after[b + 1]);
    }
    Box before = NOTHING;
    for (split.bin = 0; split.bin + 1 < BINS; split.bin++) {
        before = around(before, boxes[split.bin]);
        left += counts[split.bin];
        split.cost = price(before, left) + price(after[split.bin + 1], range.count - left);
        if (left && left < range.count && split.cost < best->cost) {
            *best = split;
        }
    }
}

static int by_key(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    if (x->key != y->key) {
        return x->key < y->key ? -1 : 1;
    }
    return x->face < y->face ? -1 : 1;
}

/* Halves the triangles along the axis on which they lie furthest apart. */
static size_t halve(Range range)
{
    Vec size = vec_minus(box_of(range).high, box_of(range).low);
    int axis = size.v[0] >= size.v[1] && size.v[0] >= size.v[2] ? 0 : size.v[1] >= size.v[2] ? 1 : 2;
    for (size_t i = 0; i < range.count; i++) {
        range.items[i].key = middle(&range.items[i], axis);
    }
    qsort(range.items, range.count, sizeof *range.items, by_key);
    return range.count / 2;
}

/* Puts the triangles of the cheaper split in front, and answers how many they are. */
static size_t part(Range range, bool even)
{
    Split best = {.cost = INFINITY};
    for (int axis = 0; !even && axis < 3; axis++) {
        try_axis(range, axis, &best);
    }
    if (best.cost == INFINITY) {
        return halve(range);
    }
    size_t front = 0;
    for (size_t i = 0; i < range.count; i++) {
        if (bin_of(&range.items[i], &best) <= best.bin) {
            Entry held = range.items[front];
            range.items[front++] = range.items[i];
            range.items[i] = held;
        }
    }
    return front;
}

static int add_leaf(Tracer *tracer, Range range)
{
    Leaf *leaf = &tracer->leaves[tracer->leaf_count++];
    for (size_t i = 0; i < range.count; i++) {
        const Vec *c = tracer->scene->faces.items[range.items[i].face].corner;
        Vec first = vec_minus(c[1], c[0]), second = vec_minus(c[2], c[0]);
        for (int k = 0; k < 3; k++) {
            leaf->corner[k][i] = c[0].v[k];
            leaf->first[k][i] = first.v[k];
            leaf->second[k][i] = second.v[k];
        }
        leaf->face[i] = range.items[i].face;
    }
    return -(int)tracer->leaf_count;
}

/* Splits the triangles until a node has all its boxes, the largest part first, then goes on in each box. */
static int build(Tracer *tracer, Range range, int depth)
{
    if (range.count <= WIDE) {
        return add_leaf(tracer, range);
    }
    size_t number = tracer->node_count++, count = 1;
    Range parts[WIDE] = {range};
    while (count < WIDE) {
        size_t largest = 0;
        for (size_t i = 1; i < count; i++) {
            largest = parts[i].count > parts[largest].count ? i : largest;
        }
        if (parts[largest].count <= WIDE) {
            break;
        }
        Range whole = parts[largest];
        size_t front = part(whole, depth >= DEEPEST);
        parts[largest].count = front;
        parts[count++] = (Range){whole.items + front, whole.count - front};
    }
    for (size_t i = 0; i < count; i++) {
        Box box = box_of(parts[i]);
        Node *node = &tracer->nodes[number];
        for (int k = 0; k < 3; k++) {
            node->side[0][k][i] = (float)(box.low.v[k] - tracer->slack);
            node->side[1][k][i] = (float)(box.high.v[k] + tracer->slack);
        }
        node->child[i] = build(tracer, parts[i], depth + 1);
    }
    return (int)number;
}

Tracer *tracer_open(const Scene *scene)
{
    Tracer *out = mem(1, sizeof *out);
    out->scene = scene;
    Range all = {.items = mem(scene->faces.count, sizeof *all.items)};
    double largest = 0;
    for (size_t i = 0; i < scene->faces.count; i++) {
        const SceneFace *face = &scene->faces.items[i];
        Vec normal = triangle_normal(face->corner);
        if (face->moving || vec_dot(normal, normal) < SMALLEST) {
            continue;
        }
        Entry *entry = &all.items[all.count++];
        entry->face = i;
        entry->box = (Box){face->corner[0], face->corner[0]};
        for (int k = 1; k < 3; k++) {
            entry->box = around(entry->box, (Box){face->corner[k], face->corner[k]});
        }
        for (int k = 0; k < 3; k++) {
            largest = fmax(largest, fmax(fabs(entry->box.low.v[k]), fabs(entry->box.high.v[k])));
        }
    }
    NEED(all.count < INT32_MAX, "the level has too many triangles");
    out->empty = !all.count;
    out->slack = SLACK * largest;
    out->nodes = mem(all.count + 1, sizeof *out->nodes);
    out->leaves = mem(all.count + 1, sizeof *out->leaves);
    out->root = out->empty ? 0 : build(out, all, 0);
    return out;
}

/* Whether the ray goes through a hole of the picture. */
static bool passes(const Tracer *tracer, size_t number, double u, double v)
{
    const SceneFace *face = &tracer->scene->faces.items[number];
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
    return material->picture.rgba[4 * (y * width + x) + 3] < SOLID;
}

/* A ray on its way: what it has met, and what it still may meet. */
typedef struct {
    const Tracer *tracer;
    double from[3], way[3];
    Hit best;
    bool found, any;
} Ray;

/* Whether a hit takes the place of the best one so far. */
static bool better(const Ray *ray, double distance, size_t face)
{
    return distance < ray->best.distance || (ray->found && distance == ray->best.distance && face < ray->best.face);
}

/* Tests the triangles of a leaf. The numbers of all four are worked out side by side. */
static void meet(Ray *ray, const Leaf *leaf)
{
    const double *o = ray->from, *d = ray->way;
    double size[WIDE], u[WIDE], v[WIDE], t[WIDE];
    for (int i = 0; i < WIDE; i++) {
        double ux = leaf->first[0][i], uy = leaf->first[1][i], uz = leaf->first[2][i];
        double vx = leaf->second[0][i], vy = leaf->second[1][i], vz = leaf->second[2][i];
        double px = d[1] * vz - d[2] * vy, py = d[2] * vx - d[0] * vz, pz = d[0] * vy - d[1] * vx;
        double sx = o[0] - leaf->corner[0][i], sy = o[1] - leaf->corner[1][i], sz = o[2] - leaf->corner[2][i];
        double qx = sy * uz - sz * uy, qy = sz * ux - sx * uz, qz = sx * uy - sy * ux;
        size[i] = ux * px + uy * py + uz * pz;
        u[i] = (sx * px + sy * py + sz * pz) / size[i];
        v[i] = (d[0] * qx + d[1] * qy + d[2] * qz) / size[i];
        t[i] = (vx * qx + vy * qy + vz * qz) / size[i];
    }
    for (int i = 0; i < WIDE; i++) {
        bool inside = fabs(size[i]) >= SMALLEST && u[i] >= 0 && u[i] <= 1 && v[i] >= 0 && u[i] + v[i] <= 1 && t[i] > 0;
        if (inside && better(ray, t[i], leaf->face[i]) && !passes(ray->tracer, leaf->face[i], u[i], v[i])) {
            ray->best = (Hit){t[i], u[i], v[i], leaf->face[i]};
            ray->found = true;
        }
    }
}

typedef struct {
    int child;
    float near;
} Waiting;

/* Lays the boxes of a node that the ray enters on the stack, the nearest last, so it is opened first. */
static size_t enter(const Node *node, const float from[static 3], const float inverse[static 3], float reach, Waiting *stack, size_t open)
{
    float near[WIDE], far[WIDE];
    for (int i = 0; i < WIDE; i++) {
        near[i] = 0;
        far[i] = reach;
    }
    for (int k = 0; k < 3; k++) {
        const float *first = node->side[inverse[k] < 0][k], *last = node->side[inverse[k] >= 0][k];
        float start = from[k], by = inverse[k];
        for (int i = 0; i < WIDE; i++) {
            float in = (first[i] - start) * by, out = (last[i] - start) * by;
            near[i] = in > near[i] ? in : near[i];
            far[i] = out < far[i] ? out : far[i];
        }
    }
    size_t base = open;
    for (int i = 0; i < WIDE; i++) {
        if (near[i] > far[i] || !node->child[i]) {
            continue;
        }
        size_t at = open++;
        for (; at > base && stack[at - 1].near < near[i]; at--) {
            stack[at] = stack[at - 1];
        }
        stack[at] = (Waiting){node->child[i], near[i]};
    }
    return open;
}

static void trace(Ray *ray)
{
    const Tracer *tracer = ray->tracer;
    if (tracer->empty) {
        return;
    }
    float from[3], inverse[3];
    for (int k = 0; k < 3; k++) {
        from[k] = (float)ray->from[k];
        inverse[k] = (float)(fabs(ray->way[k]) > 1 / FAR ? 1 / ray->way[k] : FAR);
    }
    Waiting stack[OPEN];
    stack[0] = (Waiting){tracer->root, 0};
    for (size_t open = 1; open;) {
        Waiting next = stack[--open];
        float reach = (float)ray->best.distance * ROUNDING;
        if (next.near > reach) {
            continue;
        }
        if (next.child < 0) {
            meet(ray, &tracer->leaves[-next.child - 1]);
            if (ray->found && ray->any) {
                return;
            }
        } else {
            open = enter(&tracer->nodes[next.child], from, inverse, reach, stack, open);
        }
    }
}

static Ray ray_of(const Tracer *tracer, Vec origin, Vec way, double reach, bool any)
{
    return (Ray){.tracer = tracer, .from = {origin.v[0], origin.v[1], origin.v[2]}, .way = {way.v[0], way.v[1], way.v[2]},
                 .best = {.distance = reach}, .any = any};
}

bool tracer_hit(const Tracer *tracer, Vec origin, Vec way, double reach, Hit *hit)
{
    Ray ray = ray_of(tracer, origin, way, reach, false);
    trace(&ray);
    *hit = ray.best;
    return ray.found;
}

bool tracer_blocked(const Tracer *tracer, Vec origin, Vec way, double reach)
{
    Ray ray = ray_of(tracer, origin, way, reach, true);
    trace(&ray);
    return ray.found;
}
