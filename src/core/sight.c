#include "core/sight.h"

#include <math.h>

#include "core/files.h"

/* Whether the box of a triangle lies beside the box of the line. */
static bool beside(const Triangle *t, Vec start, Vec end)
{
    for (int k = 0; k < 3; k++) {
        double a = t->corner[0].v[k], b = t->corner[1].v[k], c = t->corner[2].v[k];
        if (fmin(fmin(a, b), c) > fmax(start.v[k], end.v[k]) || fmax(fmax(a, b), c) < fmin(start.v[k], end.v[k])) {
            return true;
        }
    }
    return false;
}

bool sight_blocked(const Triangles *solid, Vec start, Vec end)
{
    Vec ray = vec_minus(end, start);
    for (size_t i = 0; i < solid->count; i++) {
        const Triangle *t = &solid->items[i];
        if (beside(t, start, end)) {
            continue;
        }
        Vec u = vec_minus(t->corner[1], t->corner[0]), v = vec_minus(t->corner[2], t->corner[0]);
        Vec p = vec_cross(ray, v);
        double size = vec_dot(u, p);
        if (fabs(size) < 1e-9) {
            continue;
        }
        Vec s = vec_minus(start, t->corner[0]), q = vec_cross(s, u);
        double first = vec_dot(s, p) / size, second = vec_dot(ray, q) / size, at = vec_dot(v, q) / size;
        if (first >= 0 && second >= 0 && first + second <= 1 && at > 0 && at < 1) {
            return true;
        }
    }
    return false;
}

static void add_primitive(Triangles *out, const Json *document, Bytes blob, const Json *primitive, const double *m)
{
    const Json *attributes = json_get(primitive, "attributes");
    Doubles points = glb_numbers(document, blob, json_get_int(attributes, "POSITION"), nullptr);
    Doubles indices = glb_numbers(document, blob, json_get_int(primitive, "indices"), nullptr);
    for (size_t i = 0; i + 2 < indices.count; i += 3) {
        Triangle triangle = {0};
        for (size_t c = 0; c < 3; c++) {
            size_t at = 3 * (size_t)indices.items[i + c];
            NEED(at + 2 < points.count, "a face of a level file names no vertex");
            const double *p = points.items + at;
            for (int k = 0; k < 3; k++) {
                triangle.corner[c].v[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
            }
        }
        PUSH(out, triangle);
    }
}

void sight_add_drawn(Triangles *solid, Bytes geometry)
{
    Bytes blob;
    const Json *document = glb_parts(geometry, &blob), *nodes = json_get(document, "nodes"), *meshes = json_get(document, "meshes");
    for (size_t i = 0; i < nodes->count; i++) {
        const Json *node = nodes->items[i];
        NEED(!json_find(node, "translation") && !json_find(node, "rotation") && !json_find(node, "scale"),
             "a level node is placed without a matrix");
        if (!json_find(node, "mesh")) {
            continue;
        }
        double matrix[16];
        json_numbers(json_get(node, "matrix"), matrix, 16);
        const Json *primitives = json_get(meshes->items[json_get_int(node, "mesh")], "primitives");
        for (size_t p = 0; p < primitives->count; p++) {
            add_primitive(solid, document, blob, primitives->items[p], matrix);
        }
    }
}
