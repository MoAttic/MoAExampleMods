#include "core/light_scene.h"

#include "core/number.h"

enum { SOLID = 128 }; /* the least alpha of a solid pixel */

/* The mean linear colour of the solid pixels of a picture, and whether some pixel is no solid one. A stored value is taken as the square
 * root of its light, which needs no power function, so every machine gets the same bits. */
static Vec mean_colour(const Picture *picture, bool *holes)
{
    uint64_t sums[3] = {0}, solid = 0;
    size_t pixels = picture->width * picture->height;
    for (size_t i = 0; i < pixels; i++) {
        const uint8_t *pixel = picture->rgba + 4 * i;
        for (int k = 0; pixel[3] >= SOLID && k < 3; k++) {
            sums[k] += (uint64_t)pixel[k] * pixel[k];
        }
        solid += pixel[3] >= SOLID;
    }
    *holes = solid < pixels;
    Vec out = {0};
    for (int k = 0; solid && k < 3; k++) {
        out.v[k] = (double)sums[k] / (double)(solid * 65025);
    }
    return out;
}

static Material read_material(const Pack *pack, const Json *row)
{
    const Json *surface = json_get(row, "pbrMetallicRoughness"), *extras = json_find(row, "extras");
    const Json *image = extras ? json_find(extras, "image") : nullptr, *mirror = extras ? json_find(extras, "mirror_s") : nullptr;
    const Json *mode = json_find(row, "alphaMode");
    Material out = {.name = json_get_text(row, "name"), .metallic = json_get_number(surface, "metallicFactor"),
                    .roughness = json_get_number(surface, "roughnessFactor"), .mirror = mirror && mirror->truth};
    if (image) {
        out.image = image->text;
        out.picture = png_read(pack_bytes(pack, out.image));
        out.albedo = mean_colour(&out.picture, &out.cutout);
        NEED(!out.cutout || (mode && !strcmp(mode->text, "MASK")), "the material %s has holes and no mask", out.name);
    } else {
        double colour[4];
        json_numbers(json_get(surface, "baseColorFactor"), colour, 4);
        out.albedo = (Vec){{colour[0] * colour[0], colour[1] * colour[1], colour[2] * colour[2]}};
    }
    for (int k = 0; k < 3; k++) {
        out.albedo.v[k] = rounded(out.albedo.v[k], 6); /* as light_scene.json holds it */
    }
    return out;
}

static void append(Doubles *out, const Doubles *values)
{
    for (size_t i = 0; i < values->count; i++) {
        PUSH(out, values->items[i]);
    }
}

static void read_meshes(Scene *scene, const Json *document, Bytes blob)
{
    const Json *meshes = json_get(document, "meshes");
    Doubles positions = {0}, normals = {0}, coordinates = {0};
    Ints indices = {0}, materials = {0};
    scene->meshes = mem(meshes->count, sizeof *scene->meshes);
    scene->mesh_count = meshes->count;
    for (size_t m = 0; m < meshes->count; m++) {
        const Json *primitives = json_get(meshes->items[m], "primitives");
        size_t first = positions.count / 3, start = materials.count;
        for (size_t p = 0; p < primitives->count; p++) {
            const Json *primitive = primitives->items[p], *attributes = json_get(primitive, "attributes");
            Doubles at = glb_numbers(document, blob, json_get_int(attributes, "POSITION"), nullptr);
            Doubles normal = glb_numbers(document, blob, json_get_int(attributes, "NORMAL"), nullptr);
            Doubles uv = glb_numbers(document, blob, json_get_int(attributes, "TEXCOORD_0"), nullptr);
            Doubles faces = glb_numbers(document, blob, json_get_int(primitive, "indices"), nullptr);
            NEED(at.count == normal.count && at.count / 3 == uv.count / 2,
                 "a vertex of the level lacks its normal or its texture coordinate");
            size_t base = positions.count / 3 - first;
            append(&positions, &at);
            append(&normals, &normal);
            append(&coordinates, &uv);
            for (size_t i = 0; i < faces.count; i++) {
                NEED(faces.items[i] < (double)(at.count / 3), "a triangle of the level names no vertex");
                PUSH(&indices, (int)(base + (size_t)faces.items[i]));
                if (i % 3 == 2) {
                    PUSH(&materials, (int)json_get_int(primitive, "material"));
                }
            }
        }
        scene->meshes[m] = (SceneMesh){first, positions.count / 3 - first, start, materials.count - start};
    }
    scene->positions = positions.items;
    scene->normals = normals.items;
    scene->coordinates = coordinates.items;
    scene->indices = indices.items;
    scene->materials_of = materials.items;
    scene->vertex_count = positions.count / 3;
    scene->triangle_count = materials.count;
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

Scene scene_read(const Pack *pack, const char *geometry, const Json *level, const Lamp *lamps, size_t lamp_count)
{
    const Json *lifts = json_find(level, "lifts");
    size_t moving = 0;
    Bytes blob;
    const Json *document = glb_parts(pack_bytes(pack, geometry), &blob);
    const Json *materials = json_get(document, "materials"), *nodes = json_get(document, "nodes");
    Scene out = {.lamps = lamps, .lamp_count = lamp_count, .material_count = materials->count};
    out.materials = mem(materials->count, sizeof *out.materials);
    for (size_t i = 0; i < materials->count; i++) {
        out.materials[i] = read_material(pack, materials->items[i]);
    }
    read_meshes(&out, document, blob);
    out.instances = mem(nodes->count, sizeof *out.instances);
    for (size_t i = 0; i < nodes->count; i++) {
        const Json *node = nodes->items[i], *mesh = json_find(node, "mesh");
        if (!mesh) {
            continue;
        }
        double matrix[16];
        json_numbers(json_get(node, "matrix"), matrix, 16);
        SceneInstance *instance = &out.instances[out.instance_count++];
        instance->mesh = (size_t)mesh->whole;
        instance->flags = lifted(lifts, node) ? SCENE_MOVING : 0;
        moving += instance->flags == SCENE_MOVING;
        for (int k = 0; k < 12; k++) {
            instance->matrix[k] = (double)(float)matrix[k % 4 * 4 + k / 4];
        }
    }
    NEED(moving == (lifts ? lifts->count : 0), "the level names %zu lifts and draws %zu of them", lifts ? lifts->count : 0, moving);
    return out;
}

static void put_floats(Buffer *out, const double *values, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        put_f32(out, values[i]);
    }
}

static void put_ints(Buffer *out, const int *values, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        put_le32(out, (uint32_t)values[i]);
    }
}

Bytes scene_write(const Scene *s)
{
    Buffer out = {0};
    put_text(&out, "MTLS");
    const size_t head[] = {1, s->vertex_count, s->triangle_count, s->mesh_count, s->instance_count, s->material_count, 0};
    for (size_t i = 0; i < COUNT(head); i++) {
        put_le32(&out, (uint32_t)head[i]);
    }
    put_floats(&out, s->positions, 3 * s->vertex_count);
    put_floats(&out, s->normals, 3 * s->vertex_count);
    put_floats(&out, s->coordinates, 2 * s->vertex_count);
    put_ints(&out, s->indices, 3 * s->triangle_count);
    put_ints(&out, s->materials_of, s->triangle_count);
    for (size_t i = 0; i < s->mesh_count; i++) {
        put_le32(&out, (uint32_t)s->meshes[i].first_vertex);
        put_le32(&out, (uint32_t)s->meshes[i].vertices);
        put_le32(&out, (uint32_t)s->meshes[i].first_triangle);
        put_le32(&out, (uint32_t)s->meshes[i].triangles);
    }
    for (size_t i = 0; i < s->instance_count; i++) {
        put_floats(&out, s->instances[i].matrix, 12);
        put_le32(&out, (uint32_t)s->instances[i].mesh);
        put_le32(&out, s->instances[i].flags);
    }
    return bytes_of(&out);
}

Json *scene_materials(const Scene *scene)
{
    Json *out = json_list();
    for (size_t i = 0; i < scene->material_count; i++) {
        const Material *m = &scene->materials[i];
        json_push(out, JSON_NEW({"name", json_text(m->name)}, {"image", m->image ? json_text(m->image) : json_null()},
                                {"albedo", json_floats(m->albedo.v, 3)}, {"metallic", json_float(m->metallic)},
                                {"roughness", json_float(m->roughness)}, {"cutout", json_bool(m->cutout)},
                                {"mirror_s", json_bool(m->mirror)}));
    }
    return out;
}

Json *scene_lamps(const Scene *scene)
{
    Json *out = json_list();
    for (size_t i = 0; i < scene->lamp_count; i++) {
        const Lamp *lamp = &scene->lamps[i];
        json_push(out, JSON_NEW({"position", json_floats(lamp->at.v, 3)}, {"color", json_floats(lamp->colour.v, 3)},
                                {"intensity", json_float(lamp->intensity)}, {"radius", json_float(lamp->radius)},
                                {"range", json_float(lamp->range)}));
    }
    return out;
}
