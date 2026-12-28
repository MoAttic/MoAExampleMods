/* The drawn level: the batches of the scenery objects and the machines, their textures and the glTF file.
 *
 * Measured on Turok 1 only: the turn direction, the y up space of scenery, and the space of an object with a skeleton. That one is z up
 * and mirrored: its place (x, y, z) stands in the level at (x, z, y). The faces of all 57 such objects wind the other way round than
 * those of scenery, and with this mapping 107 of the 109 doors and gates of the cartridge stand on a floor. */
#include <math.h>
#include <stdlib.h>

#include "core/collision.h"
#include "core/files.h"
#include "core/number.h"
#include "games/turok1/turok1.h"

enum { LARGEST_CLUSTER = 65536 }; /* vertices, the most that the game loads as one model */

static Json *member_row(const Source *source, const char *bank, Span span, int number)
{
    return SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK1, bank)}, {"index", number});
}

Library library_open(Pack *pack)
{
    Library out = {.pack = pack, .objects = layout_bank(&TUROK1, pack->source, "objects"),
                   .pictures = layout_bank(&TUROK1, pack->source, "pictures")};
    out.read = mem(out.objects.count * POSES, sizeof *out.read);
    return out;
}

/* A vertex with a zero normal points nowhere. It takes the normal of the first face that holds it, and up without one. */
static Vec normal_of_face(const SceneBatch *batch, size_t vertex)
{
    for (size_t i = 0; i < batch->faces.count; i++) {
        const int *corner = batch->faces.items[i].corner;
        if ((size_t)corner[0] != vertex && (size_t)corner[1] != vertex && (size_t)corner[2] != vertex) {
            continue;
        }
        Vec at[3];
        for (int k = 0; k < 3; k++) {
            at[k] = batch->points[corner[k]];
        }
        Vec normal = triangle_normal(at);
        double length = vec_length(normal);
        if (length > 0) {
            return vec_scaled(normal, 1 / length);
        }
    }
    return (Vec){{0, 1, 0}};
}

/* A place or a normal of a node, in the space of its object. Scenery has no node place. */
static Vec posed(const Place *node, Vec at, bool normal)
{
    if (!node) {
        return at;
    }
    Vec out = quat_rotate(node->turn, at);
    out = normal ? out : vec_add(out, node->at);
    return (Vec){{out.v[0], out.v[2], out.v[1]}};
}

static SceneBatch read_batch(Bytes raw, const Place *node)
{
    BytesList parts = members(raw);
    NEED(parts.count == 3, "a batch holds %zu parts", parts.count);
    Bytes head = plain(parts.items[0]), words = plain(parts.items[1]);
    size_t count = be32(words, 4);
    NEED(be32(words, 0) == 2 && words.size >= 8 + 2 * count, "a batch holds no word leaf");
    uint32_t texture = be32(head, 0), scale = be32(head, 16);
    SceneBatch out = {.texture = texture == UINT32_MAX ? NO_TEXTURE : (int)texture, .flags = (int)be32(head, 4),
                      .scale = {(scale >> 16) / 65536.0 / 32, (scale & 0xFFFF) / 65536.0 / 32},
                      .vertices = n64_vertices(plain(parts.items[2]), true), .tint = {be32(head, 8), be32(head, 12)}};
    uint16_t *row = mem(count, sizeof *row);
    for (size_t i = 0; i < count; i++) {
        row[i] = (uint16_t)be16(words, 8 + 2 * i);
    }
    out.faces = n64_ring_faces(row, count, out.vertices.count);
    out.points = mem(out.vertices.count, sizeof *out.points);
    for (size_t i = 0; i < out.vertices.count; i++) {
        const int *at = out.vertices.items[i].position;
        out.points[i] = posed(node, (Vec){{at[0], at[1], at[2]}}, false);
    }
    out.normals = mem(out.vertices.count, sizeof *out.normals);
    for (size_t i = 0; i < out.vertices.count; i++) {
        const int *n = out.vertices.items[i].normal;
        double length = pow(n[0] * n[0] + n[1] * n[1] + n[2] * n[2], 0.5);
        NEED(length == 0 || fabs(length - 127) < 6, "a vertex holds no unit normal");
        out.normals[i] = length == 0 ? normal_of_face(&out, i)
                                     : posed(node, (Vec){{n[0] / length, n[1] / length, n[2] / length}}, true);
    }
    return out;
}

Json *library_source(const Library *library, int number)
{
    return member_row(library->pack->source, "objects", span_at(&library->objects, (size_t)number, "object"), number);
}

static BytesList object_parts(const Library *library, int number)
{
    Span span = span_at(&library->objects, (size_t)number, "object");
    return members(cut(library->pack->source->data, span.start, span.end));
}

bool library_opens(const Library *library, int number)
{
    BytesList parts = object_parts(library, number);
    return members(member(&parts, 2)).count > 1;
}

/* The places of the nodes at the end of a clip, and how many nodes have one. */
static const Place *node_places(const BytesList *parts, const BytesList *nodes, Pose pose, size_t *count)
{
    BytesList clips = members(member(parts, 2)), chunks = members(member(&clips, pose == POSE_OPEN ? 1 : 0));
    Poses frames = turok1_clip(member(&clips, pose == POSE_OPEN ? 1 : 0));
    NEED(frames.count, "a machine has a clip of no frames");
    *count = be32(plain(member(&chunks, 2)), 4);
    int *parents = mem(nodes->count, sizeof *parents);
    memset(parents, -1, nodes->count * sizeof *parents);
    for (size_t i = 0; i < nodes->count; i++) {
        BytesList node = members(nodes->items[i]);
        Bytes links = plain(member(&node, 0));
        for (size_t k = 0; k < be32(links, 4); k++) {
            uint32_t child = be32(links, 8 + 4 * k);
            NEED(child < *count, "a node names the child %u, which has no place", child);
            parents[child] = (int)i;
        }
    }
    return world_of(parents, frames.items[frames.count - 1], *count);
}

const SceneObject *library_object(Library *library, int number, Pose pose)
{
    NEED(number >= 0 && (size_t)number < library->objects.count, "there is no object %d", number);
    SceneObject *out = &library->read[number * POSES + (int)pose];
    if (out->read) {
        return out;
    }
    *out = (SceneObject){.number = number, .pose = pose, .read = true};
    BytesList parts = object_parts(library, number);
    BytesList geometry = members(member(&parts, 1)), nodes = members(member(&geometry, 1));
    const Place *places = nullptr;
    size_t placed = 0;
    if (pose == POSE_STILL) {
        NEED(nodes.count == 1, "object %d has %zu nodes and is no scenery", number, nodes.count);
    } else {
        places = node_places(&parts, &nodes, pose, &placed);
    }
    struct {
        SceneBatch *items;
        size_t count, room;
    } drawn = {0};
    for (size_t n = 0; n < nodes.count; n++) {
        BytesList node = members(nodes.items[n]), details = members(member(&node, 2));
        BytesList batches = details.count ? members(details.items[0]) : (BytesList){0};
        NEED(!places || n < placed || !batches.count, "node %zu of object %d draws and has no place", n, number);
        for (size_t i = 0; i < batches.count; i++) {
            SceneBatch batch = read_batch(batches.items[i], places ? &places[n] : nullptr);
            if (batch.faces.count) {
                PUSH(&drawn, batch);
            }
        }
    }
    out->items = drawn.items;
    out->count = drawn.count;
    return out;
}

static const SceneObject *drawn_object(Library *library, const Placement *place)
{
    return place->made ? place->made : library_object(library, place->object, place->pose);
}

/* The chip reads the alpha of a picture in a batch that it blends, such as water, and in one of a single colour, whose alpha is the
 * picture. Any other grey picture is solid. */
static bool reads_alpha(const SceneBatch *batch, const Skin *skin)
{
    return batch->flags & FLAG_BLEND || !skin->tinted || skin->tint.light >> 8 == skin->tint.dark >> 8;
}

const SceneTexture *library_texture(Library *library, const SceneBatch *batch)
{
    if (batch->texture == NO_TEXTURE) {
        return nullptr;
    }
    const Source *source = library->pack->source;
    Span span = span_at(&library->pictures, (size_t)batch->texture, "texture");
    Bytes data = cut(source->data, span.start, span.end);
    Skin skin = {.texture = batch->texture, .tinted = n64_is_grey(data)};
    if (skin.tinted) {
        skin.tint = batch->tint;
    }
    bool blended = batch->flags & FLAG_BLEND;
    for (size_t i = 0; i < library->textures.count; i++) {
        const SceneTexture *held = &library->textures.items[i];
        if (same_skin(held->skin, skin) && held->blended == blended) {
            return held;
        }
    }
    SceneTexture out = {.skin = skin, .blended = blended, .source = member_row(source, "pictures", span, skin.texture)};
    out.texture = n64_paired_texture(data, skin.tinted ? &skin.tint : nullptr);
    out.paths = mem(out.texture.count, sizeof *out.paths);
    const char *tints = skin.tinted ? text("_%08x_%08x", skin.tint.light, skin.tint.dark) : "";
    size_t pixels = out.texture.width * out.texture.height;
    for (size_t i = 0; i < out.texture.count; i++) {
        out.paths[i] = text("textures/%s/%04d%s%s_%02zu.png", library->pack->id, skin.texture, tints, blended ? "_clear" : "", i);
        for (size_t p = 0; p < pixels; p++) {
            uint8_t *alpha = &out.texture.frames[i][4 * p + 3];
            *alpha = reads_alpha(batch, &skin) ? *alpha : 255;
            out.cutout = out.cutout || (*alpha < 255 && !blended);
        }
        pack_add_from(library->pack, out.paths[i], png_write(out.texture.width, out.texture.height, out.texture.frames[i]),
                      out.source);
    }
    PUSH(&library->textures, out);
    return &library->textures.items[library->textures.count - 1];
}

/* The turn of a placement times its scale, from object units to metres. */
static void placement_turn(const Placement *place, double out[static 3][3])
{
    /* Right handed: a quarter turn takes +z to +x. */
    static const int quarters[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};
    double turn[3][3];
    if (place->turns >= 0) {
        double s = quarters[place->turns][0], c = quarters[place->turns][1];
        double rows[3][3] = {{c, 0, s}, {0, 1, 0}, {-s, 0, c}};
        memcpy(turn, rows, sizeof turn);
    } else {
        quat_rows(place->quat, turn);
    }
    for (int i = 0; i < 9; i++) {
        out[i / 3][i % 3] = turn[i / 3][i % 3] * place->scale.v[i % 3] * TUROK1_METRES;
    }
}

void placement_faces(Library *library, const Placement *place, Triangles *out)
{
    const SceneObject *object = drawn_object(library, place);
    double turn[3][3];
    placement_turn(place, turn);
    for (size_t b = 0; b < object->count; b++) {
        const SceneBatch *batch = &object->items[b];
        for (size_t f = 0; f < batch->faces.count; f++) {
            Triangle face = {.surface = 0};
            for (int i = 0; i < 9; i++) {
                const double *at = batch->points[batch->faces.items[f].corner[i / 3]].v, *row = turn[i % 3];
                face.corner[i / 3].v[i % 3] = row[0] * at[0] + row[1] * at[1] + row[2] * at[2] + place->at.v[i % 3] * TUROK1_METRES;
            }
            PUSH(out, face);
        }
    }
}

/* The column major matrix from object units to metres. */
static Json *matrix_of(const Placement *place)
{
    double turn[3][3], out[16];
    placement_turn(place, turn);
    for (int i = 0; i < 16; i++) {
        int column = i / 4, row = i % 4;
        double value = row == 3      ? column == 3
                       : column == 3 ? place->at.v[row] * TUROK1_METRES
                                     : turn[row][column];
        out[i] = rounded(value, 7) + 0.0;
    }
    return json_floats(out, 16);
}

/* The surfaces and meshes of a level under construction. */
typedef struct {
    Library *library;
    Glb glb;
    Json *materials, *meshes;
    struct {
        struct {
            Skin skin;
            int flags;
        } *items;
        size_t count, room;
    } keys;
    struct {
        const SceneObject **items;
        size_t count, room;
    } objects; /* in the order of the meshes */
} Model;

static int64_t material_of(Model *model, const SceneBatch *batch, const SceneTexture *texture)
{
    Skin skin = texture ? texture->skin : (Skin){.texture = NO_TEXTURE};
    for (size_t i = 0; i < model->keys.count; i++) {
        if (same_skin(model->keys.items[i].skin, skin) && model->keys.items[i].flags == batch->flags) {
            return (int64_t)i;
        }
    }
    PUSH(&model->keys, (typeof(*model->keys.items)){skin, batch->flags});
    Json *extras = JSON_NEW({"source_flags", json_int(batch->flags)});
    Json *surface = JSON_NEW({"metallicFactor", json_int(0)}, {"roughnessFactor", json_int(1)});
    Json *entry = JSON_NEW({"name", json_text(texture ? text("tex%04d", batch->texture) : "plain")},
                           {"pbrMetallicRoughness", surface}, {"extras", extras});
    if (texture) {
        json_set(extras, "image", json_text(texture->paths[0]));
        json_set(extras, "variations", json_texts(texture->paths, texture->texture.count));
        json_set(extras, "frame_ticks", json_int(texture->texture.ticks));
        if (texture->blended) {
            json_set(entry, "alphaMode", json_text("BLEND"));
        }
        if (texture->cutout) {
            json_set(entry, "alphaMode", json_text("MASK"));
            json_set(entry, "alphaCutoff", json_float(0.5));
        }
    }
    if (batch->flags & FLAG_DOUBLE) {
        json_set(entry, "doubleSided", json_bool(true));
    }
    json_push(model->materials, entry);
    return (int64_t)model->materials->count - 1;
}

static Json *primitive_of(Model *model, const SceneBatch *batch)
{
    const SceneTexture *texture = library_texture(model->library, batch);
    double sx = batch->scale[0] / (texture ? (double)texture->texture.width : 1);
    double sy = batch->scale[1] / (texture ? (double)texture->texture.height : 1);
    Doubles positions = {0}, normals = {0}, uvs = {0}, indices = {0};
    for (size_t i = 0; i < batch->vertices.count; i++) {
        const N64Vertex *vertex = &batch->vertices.items[i];
        for (int k = 0; k < 3; k++) {
            PUSH(&positions, batch->points[i].v[k]);
            PUSH(&normals, batch->normals[i].v[k]);
        }
        PUSH(&uvs, vertex->st[0] * sx);
        PUSH(&uvs, vertex->st[1] * sy);
    }
    for (size_t i = 0; i < 3 * batch->faces.count; i++) {
        PUSH(&indices, batch->faces.items[i / 3].corner[i % 3]);
    }
    Json *attributes = json_object_of(nullptr, 0);
    json_set(attributes, "POSITION", glb_add(&model->glb, &positions, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "NORMAL", glb_add(&model->glb, &normals, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "TEXCOORD_0", glb_add(&model->glb, &uvs, "VEC2", FORM_F32, GL_VERTICES));
    Json *faces = glb_add(&model->glb, &indices, "SCALAR", FORM_U32, GL_INDICES);
    return JSON_NEW({"attributes", attributes}, {"indices", faces}, {"material", json_int(material_of(model, batch, texture))});
}

static int64_t mesh_of(Model *model, const SceneObject *object)
{
    static const char *const endings[POSES] = {"", "_rest", "_open"};
    for (size_t i = 0; i < model->objects.count; i++) {
        if (model->objects.items[i] == object) {
            return (int64_t)i;
        }
    }
    Json *primitives = json_list();
    for (size_t i = 0; i < object->count; i++) {
        json_push(primitives, primitive_of(model, &object->items[i]));
    }
    const char *name = object->number < 0 ? text("cut%d", -1 - object->number)
                                          : text("object%04d%s", object->number, endings[object->pose]);
    json_push(model->meshes, JSON_NEW({"name", json_text(name)}, {"primitives", primitives}));
    PUSH(&model->objects, object);
    return (int64_t)model->objects.count - 1;
}

/* A drawn placement seen from above, with its vertices. */
typedef struct {
    double at[2];
    size_t vertices;
    int node, axis;
} Spot;

static int by_axis(const void *a, const void *b)
{
    const Spot *x = a, *y = b;
    int axis = x->axis;
    if (x->at[axis] != y->at[axis]) {
        return x->at[axis] < y->at[axis] ? -1 : 1;
    }
    if (x->at[1 - axis] != y->at[1 - axis]) {
        return x->at[1 - axis] < y->at[1 - axis] ? -1 : 1;
    }
    return x->node - y->node;
}

/* Splits the spots at the middle of their longer side until each group is within the limit, and adds a node for each group. */
static void add_clusters(Json *nodes, Json *roots, Spot *spots, size_t count)
{
    size_t vertices = 0;
    double low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY};
    for (size_t i = 0; i < count; i++) {
        vertices += spots[i].vertices;
        for (int k = 0; k < 2; k++) {
            low[k] = fmin(low[k], spots[i].at[k]);
            high[k] = fmax(high[k], spots[i].at[k]);
        }
    }
    if (count >= 2 && vertices > LARGEST_CLUSTER) {
        for (size_t i = 0; i < count; i++) {
            spots[i].axis = high[1] - low[1] > high[0] - low[0];
        }
        qsort(spots, count, sizeof *spots, by_axis);
        add_clusters(nodes, roots, spots, count / 2);
        add_clusters(nodes, roots, spots + count / 2, count - count / 2);
        return;
    }
    Ints members_of = {0};
    Json *children = json_list();
    for (size_t i = 0; i < count; i++) {
        PUSH(&members_of, spots[i].node);
    }
    ints_unique(&members_of);
    for (size_t i = 0; i < count; i++) {
        json_push(children, json_int(members_of.items[i]));
    }
    const char *name = text("cluster%03zu", roots->count);
    json_push(roots, json_int((int64_t)nodes->count));
    json_push(nodes, JSON_NEW({"name", json_text(name)}, {"children", children}));
}

Bytes level_model(Library *library, const Placements *placements, Ints *objects)
{
    Model model = {.library = library, .glb = glb_new(), .materials = json_list(), .meshes = json_list()};
    Json *nodes = json_list(), *roots = json_list(), *moving = json_list(), *scenes = json_list();
    Spot *spots = mem(placements->count, sizeof *spots);
    size_t still = 0;
    for (size_t i = 0; i < placements->count; i++) {
        const Placement *place = &placements->items[i];
        const SceneObject *object = drawn_object(library, place);
        if (!object->count) {
            continue;
        }
        Json *node = JSON_NEW({"mesh", json_int(mesh_of(&model, object))}, {"matrix", matrix_of(place)},
                              {"extras", JSON_NEW({"variation", json_int(place->variation)})});
        if (place->node) {
            json_set(node, "name", json_text(place->node));
            json_push(moving, json_int((int64_t)nodes->count));
        } else {
            Spot *spot = &spots[still++];
            *spot = (Spot){.at = {place->at.v[0], place->at.v[2]}, .node = (int)nodes->count};
            for (size_t k = 0; k < object->count; k++) {
                spot->vertices += object->items[k].vertices.count;
            }
        }
        json_push(nodes, node);
    }
    NEED(still, "the level draws nothing");
    add_clusters(nodes, roots, spots, still);
    for (size_t i = 0; i < moving->count; i++) {
        json_push(roots, moving->items[i]);
    }
    for (size_t i = 0; i < model.objects.count; i++) {
        if (model.objects.items[i]->number >= 0) {
            PUSH(objects, model.objects.items[i]->number);
        }
    }
    json_push(scenes, JSON_NEW({"nodes", roots}));
    return glb_finish(&model.glb, JSON_NEW({"scene", json_int(0)}, {"scenes", scenes}, {"nodes", nodes},
                                           {"meshes", model.meshes}, {"materials", model.materials}));
}
