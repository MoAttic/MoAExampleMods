/* The objects of the importer, and the way that the renderer of the game places their corners and normals. */
#include <math.h>

#include "core/number.h"
#include "games/ragewars/ragewars.h"

static const double GRID = 5.12, NEAR = 0.3; /* units of the level grid, and how far from it a corner still moves onto it */
static const double CREASE = 0.5;            /* the cosine between two faces under which the game keeps the edge between them hard */
static const double PLANE = 0.9999;          /* above it two faces lie in one plane, and share their vertices */
enum { MIRROR = 33648 };                     /* the glTF code of a texture that repeats mirrored */

/* The numbers of an accessor, which may share its view with others. */
static Doubles read_numbers(const Json *document, Bytes blob, int64_t number, size_t width)
{
    static const struct {
        int64_t code;
        size_t size;
    } forms[] = {{5126, 4}, {5125, 4}, {5123, 2}, {5121, 1}};
    const Json *accessors = json_get(document, "accessors"), *views = json_get(document, "bufferViews");
    NEED(number >= 0 && (size_t)number < accessors->count, "an object names no accessor %lld", (long long)number);
    const Json *entry = accessors->items[number], *offset = json_find(entry, "byteOffset");
    int64_t code = json_get_int(entry, "componentType"), view = json_get_int(entry, "bufferView"), count = json_get_int(entry, "count");
    static const char *const kinds[] = {"SCALAR", "VEC2", "VEC3", "VEC4"};
    NEED(!strcmp(json_get_text(entry, "type"), kinds[width - 1]), "accessor %lld of an object holds no %s", (long long)number, kinds[width - 1]);
    NEED(view >= 0 && (size_t)view < views->count && count >= 0, "accessor %lld of an object has no view", (long long)number);
    size_t form = 0;
    while (form < COUNT(forms) && forms[form].code != code) {
        form++;
    }
    NEED(form < COUNT(forms), "accessor %lld of an object has an unknown form", (long long)number);
    size_t step = forms[form].size, all = (size_t)count * width;
    size_t start = (size_t)json_get_int(views->items[view], "byteOffset") + (offset ? (size_t)json_number(offset) : 0);
    Bytes part = cut(blob, start, start + step * all);
    Doubles out = {.items = mem(all, sizeof *out.items), .count = all, .room = all};
    for (size_t i = 0; i < all; i++) {
        out.items[i] = code == 5126 ? le_float(part, 4 * i) : step == 4 ? (double)le32(part, 4 * i) : step == 2 ? le16(part, 2 * i) : u8(part, i);
    }
    return out;
}

static Vec three(const Doubles *values, size_t width, size_t number)
{
    const double *at = values->items + width * number;
    return (Vec){{at[0], at[1], at[2]}};
}

/* One part, with only the vertices that its triangles use, in their old order. */
static RagePart read_part(const Json *document, Bytes blob, const Json *primitive)
{
    static const struct {
        const char *name;
        size_t width;
    } wanted[] = {{"POSITION", 3}, {"NORMAL", 3}, {"TEXCOORD_0", 2}, {"COLOR_0", 4}, {"_BAKED_LIGHT", 4}};
    const Json *attributes = json_get(primitive, "attributes");
    Doubles held[COUNT(wanted)], corners = read_numbers(document, blob, json_get_int(primitive, "indices"), 1);
    for (size_t i = 0; i < COUNT(wanted); i++) {
        held[i] = read_numbers(document, blob, json_get_int(attributes, wanted[i].name), wanted[i].width);
        NEED(held[i].count / wanted[i].width == held[0].count / 3, "a vertex of an object lacks its %s", wanted[i].name);
    }
    size_t count = held[0].count / 3;
    int *number = mem(count, sizeof *number);
    NEED(corners.count % 3 == 0, "an object has no whole triangles");
    for (size_t i = 0; i < corners.count; i++) {
        NEED(corners.items[i] < (double)count, "a triangle of an object names no vertex");
        number[(size_t)corners.items[i]] = 1;
    }
    RagePart out = {.vertices = mem(count, sizeof *out.vertices), .faces = mem(corners.count / 3, sizeof *out.faces),
                    .face_count = corners.count / 3};
    for (size_t i = 0; i < count; i++) {
        if (!number[i]) {
            continue;
        }
        const double *uv = held[2].items + 2 * i;
        number[i] = (int)out.vertex_count;
        out.vertices[out.vertex_count++] = (RageVertex){.place = three(&held[0], 3, i), .normal = three(&held[1], 3, i), .uv = {uv[0], uv[1]},
                                                        .colour = three(&held[3], 4, i), .baked = three(&held[4], 4, i),
                                                        .lit = held[4].items[4 * i + 3] > 0};
    }
    for (size_t i = 0; i < corners.count; i++) {
        out.faces[i / 3][i % 3] = number[(size_t)corners.items[i]];
    }
    const Json *materials = json_get(document, "materials"), *samplers = json_get(document, "samplers");
    size_t material = (size_t)json_get_int(primitive, "material");
    NEED(material < materials->count && samplers->count == materials->count, "an object has no sampler for each material");
    out.material = materials->items[material];
    out.mirror = json_get_int(samplers->items[material], "wrapS") == MIRROR;
    return out;
}

RageModel rage_model(Bytes file)
{
    NEED(file.size > 20 && !memcmp(file.data, "glTF", 4), "an object file is no glb");
    Bytes blob;
    const Json *document = glb_parts(file, &blob), *meshes = json_get(document, "meshes");
    size_t count = 0;
    for (size_t i = 0; i < meshes->count; i++) {
        count += json_get(meshes->items[i], "primitives")->count;
    }
    RageModel out = {.parts = mem(count, sizeof *out.parts)};
    for (size_t i = 0; i < meshes->count; i++) {
        const Json *primitives = json_get(meshes->items[i], "primitives");
        for (size_t p = 0; p < primitives->count; p++) {
            out.parts[out.count++] = read_part(document, blob, primitives->items[p]);
        }
    }
    return out;
}

static bool any(Vec v) { return v.v[0] != 0 || v.v[1] != 0 || v.v[2] != 0; }

RagePart rage_creased(const RagePart *part)
{
    size_t corners = 3 * part->face_count;
    int *first = mem(part->vertex_count, sizeof *first), *next = mem(corners, sizeof *next), *from = mem(corners, sizeof *from);
    RagePart out = *part;
    out.vertices = mem(corners, sizeof *out.vertices);
    out.vertex_count = 0;
    out.faces = mem(part->face_count, sizeof *out.faces);
    for (size_t i = 0; i < part->vertex_count; i++) {
        first[i] = -1;
    }
    /* The split vertices of one old vertex form a chain, in the order in which they were made. */
    for (size_t i = 0; i < corners; i++) {
        const int *face = part->faces[i / 3];
        int old = face[i % 3], *at = &first[old];
        Vec a = part->vertices[face[0]].place, u = vec_minus(part->vertices[face[1]].place, a), v = vec_minus(part->vertices[face[2]].place, a);
        Vec normal = unit_vec(vec_cross(u, v));
        while (*at >= 0) {
            Vec own = out.vertices[*at].normal;
            if (vec_dot(own, normal) > PLANE || (!any(own) && !any(normal))) {
                break;
            }
            at = &next[*at];
        }
        if (*at < 0) {
            *at = (int)out.vertex_count++;
            next[*at] = -1;
            from[*at] = old;
            out.vertices[*at] = part->vertices[old];
            out.vertices[*at].normal = normal;
        }
        out.faces[i / 3][i % 3] = *at;
    }
    Vec *smooth = mem(out.vertex_count, sizeof *smooth);
    for (size_t i = 0; i < out.vertex_count; i++) {
        const RageVertex *own = &out.vertices[i];
        bool near = false;
        for (size_t k = 0; k < out.vertex_count; k++) {
            const RageVertex *other = &out.vertices[k];
            bool together = own->place.v[0] == other->place.v[0] && own->place.v[1] == other->place.v[1] && own->place.v[2] == other->place.v[2];
            if (together && vec_dot(own->normal, other->normal) > CREASE) {
                smooth[i] = vec_add(smooth[i], other->normal);
                near = true;
            }
        }
        smooth[i] = near ? smooth[i] : own->normal;
    }
    for (size_t i = 0; i < out.vertex_count; i++) {
        out.vertices[i].normal = smooth[i];
    }
    return out;
}

static double on_grid(double at)
{
    double line = (double)whole(at / GRID) * GRID;
    return fabs(line - at) <= NEAR ? line : at;
}

Vec rage_weld(const Matrix *matrix, Vec point)
{
    Vec sum = {0};
    for (int axis = 0; axis < 3; axis++) {
        Vec column = {{matrix->v[0][axis], matrix->v[1][axis], matrix->v[2][axis]}};
        double scale = sqrt(vec_dot(column, column));
        if (scale > 0) {
            double local = on_grid(point.v[axis] * scale);
            for (int r = 0; r < 3; r++) {
                sum.v[r] += column.v[r] / scale * local;
            }
        }
    }
    return (Vec){{on_grid(sum.v[0] + matrix->v[0][3]), on_grid(sum.v[1] + matrix->v[1][3]), on_grid(sum.v[2] + matrix->v[2][3])}};
}
