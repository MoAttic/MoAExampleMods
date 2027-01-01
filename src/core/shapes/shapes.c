#include "core/shapes/shapes.h"

#include "core/files.h"
#include "core/level.h"

/* White takes the grey of a texel and black takes none, so a grey picture keeps its grey and its alpha. */
static const Tint AS_GREY = {0xFFFFFFFF, 0x000000FF};

/* What a shape needs to know of a picture. */
typedef struct {
    size_t width, height;
    bool grey, holes;
    const char *path; /* of its first frame, or NULL for an empty one */
} Held;

typedef struct {
    Held *items;
    size_t count;
    Ints grey;
} Pictures;

bool shapes_blank(Bytes data)
{
    data = plain(data);
    return data.size <= 8 && all_zero(data);
}

static Json *member_source(const Pack *pack, const Layout *layout, const char *bank, Span span, size_t number)
{
    Json *sources = json_list();
    json_push(sources, SOURCE_SPAN(pack->source, span.start, span.end, {"slot", (int64_t)layout_slot(layout, bank)},
                                   {"index", (int64_t)number}));
    return sources;
}

static void add_picture(Pack *pack, const Layout *layout, Span span, size_t number, Held *held, Json *row)
{
    Bytes data = cut(pack->source->data, span.start, span.end);
    held->grey = n64_is_grey(data);
    Texture texture = n64_stored_texture(data, held->grey ? &AS_GREY : nullptr);
    held->width = texture.width;
    held->height = texture.height;
    size_t pixels = texture.width * texture.height;
    Json *sources = member_source(pack, layout, "pictures", span, number), *files = json_list();
    for (size_t i = 0; i < texture.count; i++) {
        MemMark mark = mem_mark();
        Bytes file = png_write(texture.width, texture.height, texture.frames[i]);
        Picture back = png_read(file);
        NEED(back.width == texture.width && back.height == texture.height && !memcmp(back.rgba, texture.frames[i], 4 * pixels),
             "picture %zu reads back other pixels than the cartridge holds", number);
        file = mem_free_but(mark, file);
        const char *path = text("textures/%s/pictures/%04zu_%02zu.png", pack->id, number, i);
        pack_add(pack, path, file, sources);
        held->holes = held->holes || has_holes(texture.frames[i], pixels);
        held->path = i ? held->path : path;
        json_push(files, json_text(path));
    }
    json_set(row, "files", files);
    json_set(row, "width", json_int((int64_t)texture.width));
    json_set(row, "height", json_int((int64_t)texture.height));
    json_set(row, "grey", json_bool(held->grey));
}

static void add_list(Pack *pack, const Layout *layout, const char *name, const char *bank, Json *report)
{
    Span span = layout_span(layout, pack->source, bank);
    pack_add_from(pack, text("data/%s/%s.json", pack->id, name), json_write(report, false),
                  SOURCE_SPAN(pack->source, span.start, span.end, {"slot", (int64_t)layout_slot(layout, bank)}));
}

static Pictures export_pictures(Pack *pack, const Layout *layout)
{
    Spans bank = layout_bank(layout, pack->source, "pictures");
    Pictures out = {.items = mem(bank.count, sizeof *out.items), .count = bank.count};
    Json *rows = json_list();
    int64_t written = 0;
    for (size_t i = 0; i < bank.count; i++) {
        Span span = bank.items[i];
        Json *row = JSON_NEW({"picture", json_int((int64_t)i)});
        if (span.start == span.end || shapes_blank(cut(pack->source->data, span.start, span.end))) {
            json_set(row, "empty", json_bool(true));
        } else {
            add_picture(pack, layout, span, i, &out.items[i], row);
            written++;
            if (out.items[i].grey) {
                PUSH(&out.grey, (int)i);
            }
        }
        json_push(rows, row);
    }
    add_list(pack, layout, "pictures", "pictures",
             JSON_NEW({"schema", json_text("modinstaller.pictures/1")}, {"pictures", json_int((int64_t)bank.count)},
                      {"written", json_int(written)}, {"empty", json_int((int64_t)bank.count - written)}, {"rows", rows}));
    return out;
}

static Json *material_of(const Batch *batch, const Pictures *pictures)
{
    int number = batch->skin.texture;
    Json *surface = JSON_NEW({"metallicFactor", json_int(0)}, {"roughnessFactor", json_int(1)});
    Json *out = JSON_NEW({"name", json_text(number == NO_TEXTURE ? "plain" : text("tex%04d", number))},
                         {"pbrMetallicRoughness", surface});
    if (number == NO_TEXTURE) {
        double colour[4];
        for (int k = 0; k < 4; k++) {
            colour[k] = batch->colour[k] / 255.0;
        }
        json_set(surface, "baseColorFactor", json_floats(colour, 4));
    } else {
        NEED(number >= 0 && (size_t)number < pictures->count, "a shape names the picture %d of %zu", number, pictures->count);
        const Held *held = &pictures->items[number];
        Json *extras = JSON_NEW({"picture", json_int(number)}, {"mirror_s", json_bool(batch->mirror)});
        if (held->path) {
            json_set(extras, "image", json_text(held->path));
        }
        if (batch->skin.tinted) {
            json_set(extras, "tint", json_floats((double[]){batch->skin.tint.light, batch->skin.tint.dark}, 2));
        }
        json_set(out, "extras", extras);
        if (batch->blend) {
            json_set(out, "alphaMode", json_text("BLEND"));
        } else if (held->holes) {
            json_set(out, "alphaMode", json_text("MASK"));
            json_set(out, "alphaCutoff", json_float(0.5));
        }
    }
    if (batch->double_sided) {
        json_set(out, "doubleSided", json_bool(true));
    }
    return out;
}

static Json *primitive_of(Glb *glb, const Batch *batch, const Pictures *pictures, int64_t material)
{
    int number = batch->skin.texture;
    const Held *held = number >= 0 && (size_t)number < pictures->count ? &pictures->items[number] : nullptr;
    double width = held && held->width ? (double)held->width : 1, height = held && held->height ? (double)held->height : 1;
    Doubles positions = {0}, uvs = {0}, joints = {0}, stored = {0}, flags = {0}, added = {0}, indices = {0};
    Doubles normals = level_normals(batch);
    bool adds = false;
    for (size_t i = 0; i < batch->corner_count; i++) {
        const Corner *corner = &batch->corners[i];
        for (int k = 0; k < 3; k++) {
            PUSH(&positions, corner->position.v[k]);
            PUSH(&stored, corner->stored[k]);
            PUSH(&added, corner->added[k]);
            adds = adds || corner->added[k];
        }
        PUSH(&uvs, corner->uv[0] / width);
        PUSH(&uvs, corner->uv[1] / height);
        PUSH(&joints, corner->joint);
        PUSH(&flags, corner->flags);
    }
    for (size_t i = 0; i < 3 * batch->faces.count; i++) {
        PUSH(&indices, batch->faces.items[i / 3].corner[i % 3]);
    }
    Json *attributes = json_object_of(nullptr, 0);
    json_set(attributes, "POSITION", glb_add(glb, &positions, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "NORMAL", glb_add(glb, &normals, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "TEXCOORD_0", glb_add(glb, &uvs, "VEC2", FORM_F32, GL_VERTICES));
    json_set(attributes, "_JOINT", glb_add(glb, &joints, "SCALAR", FORM_F32, GL_VERTICES));
    json_set(attributes, "_STORED", glb_add(glb, &stored, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "_FLAGS", glb_add(glb, &flags, "SCALAR", FORM_F32, GL_VERTICES));
    if (adds) {
        json_set(attributes, "_ADDED", glb_add(glb, &added, "VEC3", FORM_F32, GL_VERTICES));
    }
    Json *faces = glb_add(glb, &indices, "SCALAR", FORM_U32, GL_INDICES);
    return JSON_NEW({"attributes", attributes}, {"indices", faces}, {"material", json_int(material)});
}

/* Refuses a file whose places or triangles are not those of the batches. */
static void read_back(Bytes file, const Batches *batches, size_t object, size_t variant)
{
    Bytes blob;
    const Json *model = glb_parts(file, &blob);
    const Json *primitives = json_get(json_get(model, "meshes")->items[0], "primitives");
    size_t at = 0;
    for (size_t b = 0; b < batches->count; b++) {
        const Batch *batch = &batches->items[b];
        if (!batch->faces.count) {
            continue;
        }
        NEED(at < primitives->count, "shape %zu_%zu reads back fewer parts than the cartridge holds", object, variant);
        const Json *primitive = primitives->items[at++];
        Doubles places = glb_numbers(model, blob, json_get_int(json_get(primitive, "attributes"), "POSITION"), nullptr);
        Doubles indices = glb_numbers(model, blob, json_get_int(primitive, "indices"), nullptr);
        NEED(places.count == 3 * batch->corner_count && indices.count == 3 * batch->faces.count,
             "shape %zu_%zu reads back another count than the cartridge holds", object, variant);
        for (size_t i = 0; i < places.count; i++) {
            NEED(places.items[i] == (double)(float)batch->corners[i / 3].position.v[i % 3],
                 "shape %zu_%zu reads back another place than the cartridge holds", object, variant);
        }
        for (size_t i = 0; i < indices.count; i++) {
            NEED(indices.items[i] == batch->faces.items[i / 3].corner[i % 3],
                 "shape %zu_%zu reads back another triangle than the cartridge holds", object, variant);
        }
    }
    NEED(at == primitives->count, "shape %zu_%zu reads back more parts than the cartridge holds", object, variant);
}

typedef struct {
    Bytes file; /* of no bytes for a shape that draws nothing */
    int64_t triangles, vertices;
} Shape;

static Shape shape_of(const Batches *batches, const Pictures *pictures, size_t object, size_t variant)
{
    Glb glb = glb_new();
    Json *materials = json_list(), *primitives = json_list();
    int64_t triangles = 0, vertices = 0;
    for (size_t b = 0; b < batches->count; b++) {
        const Batch *batch = &batches->items[b];
        if (!batch->faces.count) {
            continue;
        }
        json_push(primitives, primitive_of(&glb, batch, pictures, (int64_t)materials->count));
        json_push(materials, material_of(batch, pictures));
        triangles += (int64_t)batch->faces.count;
        vertices += (int64_t)batch->corner_count;
    }
    if (!primitives->count) {
        return (Shape){0};
    }
    Json *nodes = json_list(), *roots = json_list(), *scenes = json_list(), *meshes = json_list();
    json_push(meshes, JSON_NEW({"primitives", primitives}));
    json_push(nodes, JSON_NEW({"mesh", json_int(0)}, {"name", json_text(text("object%04zu_%02zu", object, variant))}));
    json_push(roots, json_int(0));
    json_push(scenes, JSON_NEW({"nodes", roots}));
    Bytes file = glb_finish(&glb, JSON_NEW({"scene", json_int(0)}, {"scenes", scenes}, {"nodes", nodes}, {"meshes", meshes},
                                           {"materials", materials}));
    read_back(file, batches, object, variant);
    return (Shape){file, triangles, vertices};
}

/* Adds one shape and answers whether it draws anything. All that the reading and the writing took is freed again but the file. */
static bool add_shape(Pack *pack, const ShapeReader *reader, const Pictures *pictures, Bytes data, Json *sources, size_t object,
                      size_t variant, Json *row)
{
    MemMark mark = mem_mark();
    Batches batches = shapes_blank(data) ? (Batches){0} : reader->read(data, variant, &pictures->grey);
    Shape shape = shape_of(&batches, pictures, object, variant);
    if (!shape.file.size) {
        mem_free_since(mark);
        return false;
    }
    Bytes file = mem_free_but(mark, shape.file);
    const char *path = text("models/%s/shapes/%04zu_%02zu.glb", pack->id, object, variant);
    pack_add(pack, path, file, sources);
    json_set(row, "file", json_text(path));
    json_set(row, "triangles", json_int(shape.triangles));
    json_set(row, "vertices", json_int(shape.vertices));
    return true;
}

static void export_shapes(Pack *pack, const Layout *layout, const ShapeReader *reader, const Pictures *pictures)
{
    Spans bank = layout_bank(layout, pack->source, "objects");
    Json *rows = json_list();
    int64_t shapes = 0, written = 0;
    for (size_t object = 0; object < bank.count; object++) {
        Span span = bank.items[object];
        Bytes data = cut(pack->source->data, span.start, span.end);
        bool blank = shapes_blank(data);
        size_t variants = blank ? 1 : reader->variants(data);
        Json *sources = blank ? nullptr : member_source(pack, layout, "objects", span, object);
        for (size_t variant = 0; variant < variants; variant++) {
            Json *row = JSON_NEW({"object", json_int((int64_t)object)}, {"variant", json_int((int64_t)variant)});
            if (add_shape(pack, reader, pictures, data, sources, object, variant, row)) {
                written++;
            } else {
                json_set(row, "empty", json_bool(true));
            }
            shapes++;
            json_push(rows, row);
        }
    }
    add_list(pack, layout, "shapes", "objects",
             JSON_NEW({"schema", json_text("modinstaller.shapes/1")}, {"objects", json_int((int64_t)bank.count)},
                      {"shapes", json_int(shapes)}, {"written", json_int(written)}, {"empty", json_int(shapes - written)},
                      {"rows", rows}));
}

void shapes_export(Pack *pack, const Layout *layout, const ShapeReader *reader)
{
    Pictures pictures = export_pictures(pack, layout);
    export_shapes(pack, layout, reader, &pictures);
}
