#include "core/light_scene.h"

#include <math.h>

#include "core/number.h"

enum { SOLID = 128 }; /* the least alpha of a solid pixel */
static const double SMALLEST = 1e-12;

Vec unit_vec(Vec v)
{
    double length = sqrt(vec_dot(v, v));
    return length > SMALLEST ? (Vec){{v.v[0] / length, v.v[1] / length, v.v[2] / length}} : (Vec){0};
}

static Vec to_six(Vec v) { return (Vec){{rounded(v.v[0], 6), rounded(v.v[1], 6), rounded(v.v[2], 6)}}; }

/* A stored value is taken as the square root of its light, which needs no power function, so every machine gets the same bits. */
Material scene_painted(const char *image, Picture picture, bool mirror)
{
    uint64_t sums[3] = {0}, solid = 0;
    size_t pixels = picture.width * picture.height;
    for (size_t i = 0; i < pixels; i++) {
        const uint8_t *pixel = picture.rgba + 4 * i;
        for (int k = 0; pixel[3] >= SOLID && k < 3; k++) {
            sums[k] += (uint64_t)pixel[k] * pixel[k];
        }
        solid += pixel[3] >= SOLID;
    }
    Material out = {.image = image, .cutout = solid < pixels, .mirror = mirror, .picture = picture};
    for (int k = 0; solid && k < 3; k++) {
        out.albedo.v[k] = (double)sums[k] / (double)(solid * 65025);
    }
    out.albedo = to_six(out.albedo);
    return out;
}

Material scene_plain(const double stored[static 3])
{
    return (Material){.albedo = to_six((Vec){{stored[0] * stored[0], stored[1] * stored[1], stored[2] * stored[2]}})};
}

static Material read_material(const Pack *pack, const Json *row)
{
    const Json *extras = json_find(row, "extras"), *mode = json_find(row, "alphaMode");
    const Json *image = extras ? json_find(extras, "image") : nullptr, *mirror = extras ? json_find(extras, "mirror_s") : nullptr;
    if (!image) {
        const Json *factor = json_find(json_get(row, "pbrMetallicRoughness"), "baseColorFactor");
        double colour[4] = {1, 1, 1, 1}; /* what glTF says of a material without a colour */
        if (factor) {
            json_numbers(factor, colour, 4);
        }
        return scene_plain(colour);
    }
    Material out = scene_painted(image->text, png_read(pack_bytes(pack, image->text)), mirror && mirror->truth);
    NEED(!out.cutout || (mode && strcmp(mode->text, "OPAQUE") != 0), "the material %s has holes and is drawn solid", json_get_text(row, "name"));
    return out;
}

static Vec row_apply(const double *row, const double *at, double last)
{
    Vec out;
    for (size_t r = 0; r < 3; r++) {
        out.v[r] = row[4 * r] * at[0] + row[4 * r + 1] * at[1] + row[4 * r + 2] * at[2];
        out.v[r] += last != 0 ? row[4 * r + 3] : 0;
    }
    return out;
}

/* The triangles of one part of a mesh, placed by the matrix of its node. */
static void add_part(Scene *scene, const Json *document, Bytes blob, const Json *part, const double m[static 12], int piece, bool moving)
{
    double cofactors[12] = {0}; /* a normal turns by them, so an uneven scale keeps it right */
    for (int k = 0; k < 9; k++) {
        int r = k / 3, c = k % 3, r1 = (r + 1) % 3, r2 = (r + 2) % 3, c1 = (c + 1) % 3, c2 = (c + 2) % 3;
        cofactors[4 * r + c] = m[4 * r1 + c1] * m[4 * r2 + c2] - m[4 * r1 + c2] * m[4 * r2 + c1];
    }
    const Json *attributes = json_get(part, "attributes");
    Doubles at = glb_numbers(document, blob, json_get_int(attributes, "POSITION"), nullptr);
    Doubles normal = glb_numbers(document, blob, json_get_int(attributes, "NORMAL"), nullptr);
    Doubles uv = glb_numbers(document, blob, json_get_int(attributes, "TEXCOORD_0"), nullptr);
    Doubles corners = glb_numbers(document, blob, json_get_int(part, "indices"), nullptr);
    const Json *painted = json_find(attributes, "COLOR_0");
    Doubles paint = painted ? glb_numbers(document, blob, painted->whole, nullptr) : (Doubles){0};
    int64_t material = json_get_int(part, "material");
    NEED(!painted || paint.count == at.count, "a vertex of the level lacks its paint");
    NEED(at.count == normal.count && at.count / 3 == uv.count / 2, "a vertex of the level lacks its normal or its texture coordinate");
    NEED(corners.count % 3 == 0 && material >= 0 && (size_t)material < scene->material_count, "a part of the level names no material");
    for (size_t i = 0; i < corners.count; i += 3) {
        SceneFace face = {.material = (int)material, .piece = piece, .moving = moving};
        for (size_t k = 0; k < 3; k++) {
            size_t vertex = (size_t)corners.items[i + k];
            NEED(vertex < at.count / 3, "a triangle of the level names no vertex");
            face.corner[k] = row_apply(m, at.items + 3 * vertex, 1);
            face.normal[k] = unit_vec(row_apply(cofactors, normal.items + 3 * vertex, 0));
            face.paint[k] = (Vec){{1, 1, 1}};
            if (painted) {
                memcpy(face.paint[k].v, paint.items + 3 * vertex, sizeof face.paint[k].v);
            }
            memcpy(face.uv[k], uv.items + 2 * vertex, sizeof face.uv[k]);
        }
        PUSH(&scene->faces, face);
    }
}

/* Whether a lift of the level moves a node. */
static bool lifted(const Json *lifts, const Json *node)
{
    const Json *name = json_find(node, "name");
    for (size_t i = 0; name && lifts && i < lifts->count; i++) {
        if (!strcmp(json_get_text(lifts->items[i], "node"), name->text)) {
            return true;
        }
    }
    return false;
}

Scene scene_read(const Pack *pack, const char *geometry, const Json *level)
{
    const Json *lifts = json_find(level, "lifts");
    size_t moving = 0;
    Bytes blob;
    const Json *document = glb_parts(pack_bytes(pack, geometry), &blob);
    const Json *materials = json_get(document, "materials"), *nodes = json_get(document, "nodes"), *meshes = json_get(document, "meshes");
    Scene out = {.materials = mem(materials->count, sizeof *out.materials), .material_count = materials->count};
    for (size_t i = 0; i < materials->count; i++) {
        out.materials[i] = read_material(pack, materials->items[i]);
    }
    for (size_t i = 0; i < nodes->count; i++) {
        const Json *node = nodes->items[i], *mesh = json_find(node, "mesh");
        if (!mesh) {
            continue;
        }
        double matrix[16], rows[12];
        json_numbers(json_get(node, "matrix"), matrix, 16);
        for (int k = 0; k < 12; k++) {
            rows[k] = (double)(float)matrix[k % 4 * 4 + k / 4];
        }
        bool moves = lifted(lifts, node);
        moving += moves;
        NEED(mesh->whole >= 0 && (size_t)mesh->whole < meshes->count, "a node of the level names no mesh");
        const Json *parts = json_get(meshes->items[mesh->whole], "primitives");
        for (size_t p = 0; p < parts->count; p++) {
            add_part(&out, document, blob, parts->items[p], rows, (int)i, moves);
        }
    }
    NEED(moving == (lifts ? lifts->count : 0), "the level names %zu lifts and draws %zu of them", lifts ? lifts->count : 0, moving);
    return out;
}
