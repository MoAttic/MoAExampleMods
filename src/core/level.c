#include "core/level.h"

#include <math.h>
#include <stdlib.h>

#include "core/files.h"
#include "core/number.h"

enum { LARGEST_CLUSTER = 65536 }; /* vertices, the most that the game loads as one model */

Vec matrix_apply(const Matrix *m, Vec p)
{
    Vec out;
    for (int r = 0; r < 3; r++) {
        out.v[r] = m->v[r][0] * p.v[0] + m->v[r][1] * p.v[1] + m->v[r][2] * p.v[2] + m->v[r][3];
    }
    return out;
}

Vec level_metres(Vec at, double unit) { return (Vec){{at.v[0] * unit, at.v[1] * unit, -at.v[2] * unit}}; }

Json *rounded_vec(Vec at)
{
    return json_floats((double[]){rounded(at.v[0], 4) + 0.0, rounded(at.v[1], 4) + 0.0, rounded(at.v[2], 4) + 0.0}, 3);
}

Quat yaw_quat(int yaw)
{
    double half = yaw * M_PI / 32767 / 2;
    return (Quat){{0, sin(half), 0, cos(half)}};
}

double level_heading(int yaw) { return rounded(-yaw * M_PI / 32767, 5) + 0.0; }

Matrix level_placement(Vec at, Vec scale, Quat turn, double unit)
{
    double rows[3][3];
    Matrix out;
    quat_rows(turn, rows);
    for (int r = 0; r < 3; r++) {
        const double row[] = {rows[r][0] * scale.v[0], rows[r][2] * scale.v[2], rows[r][1] * scale.v[1], at.v[r]};
        for (int c = 0; c < 4; c++) {
            out.v[r][c] = row[c] * unit * (r == 2 ? -1 : 1);
        }
    }
    return out;
}

bool level_fits(const Matrix *matrix, const double bounds[static 6], double slack, const Batches *batches, double unit)
{
    double found[6] = {INFINITY, INFINITY, INFINITY, -INFINITY, -INFINITY, -INFINITY};
    for (size_t b = 0; b < batches->count; b++) {
        for (size_t i = 0; i < batches->items[b].corner_count; i++) {
            Vec at = matrix_apply(matrix, batches->items[b].corners[i].position);
            for (int k = 0; k < 3; k++) {
                double value = (at.v[k] - matrix->v[k][3]) / unit * (k == 2 ? -1 : 1);
                found[k] = fmin(found[k], value);
                found[3 + k] = fmax(found[3 + k], value);
            }
        }
    }
    bool out = batches->count > 0;
    for (int k = 0; k < 6; k++) {
        out = out && fabs(found[k] - bounds[k]) <= fabs(bounds[k]) / 100 + slack;
    }
    return out;
}

void level_pose(Batches *batches, const Place *pose, size_t joints)
{
    for (size_t b = 0; b < batches->count; b++) {
        for (size_t i = 0; i < batches->items[b].corner_count; i++) {
            Corner *corner = &batches->items[b].corners[i];
            NEED((size_t)corner->joint < joints, "a vertex names the node %d of %zu", corner->joint, joints);
            const Place *place = &pose[corner->joint];
            corner->position = vec_add(place->at, quat_rotate(place->turn, corner->position));
            corner->normal = quat_rotate(place->turn, corner->normal);
        }
    }
}

static bool blends(const LevelPictures *pictures, const Batch *batch) { return pictures->blends && batch->blend; }

const LevelPicture *level_picture(const LevelPictures *pictures, const Batch *batch)
{
    for (size_t i = 0; i < pictures->list.count; i++) {
        if (same_skin(pictures->list.items[i].skin, batch->skin) && pictures->list.items[i].blend == blends(pictures, batch)) {
            return &pictures->list.items[i];
        }
    }
    return nullptr;
}

bool level_picture_add(LevelPictures *pictures, const Batch *batch)
{
    bool blend = blends(pictures, batch), flat = batch->blend && !blend;
    if (batch->skin.texture == NO_TEXTURE) {
        return !flat;
    }
    const LevelPicture *held = level_picture(pictures, batch);
    if (held) {
        return held->drawn;
    }
    const Source *source = pictures->pack->source;
    int number = batch->skin.texture;
    Span span = span_at(&pictures->bank, (size_t)number, "texture");
    Texture texture = n64_paired_texture(cut(source->data, span.start, span.end), batch->skin.tinted ? &batch->skin.tint : nullptr);
    bool numbered = texture.count > 1;
    size_t first = 0;
    if (pictures->sets && texture.count == pictures->sets) {
        NEED(pictures->set < pictures->sets, "there is no set %zu of %zu", pictures->set, pictures->sets);
        first = pictures->set;
        texture.frames += first;
        texture.count = 1;
    }
    LevelPicture out = {.skin = batch->skin, .count = texture.count, .width = texture.width, .height = texture.height,
                        .ticks = texture.ticks, .blend = blend};
    size_t pixels = texture.width * texture.height;
    for (size_t f = 0; f < texture.count; f++) {
        out.cutout = out.cutout || has_holes(texture.frames[f], pixels);
    }
    out.drawn = !flat || !out.cutout;
    out.cutout = out.cutout && !batch->blend;
    out.paths = mem(texture.count, sizeof *out.paths);
    const char *tints = batch->skin.tinted ? text("_%08x_%08x", batch->skin.tint.light, batch->skin.tint.dark) : "";
    Json *sources = json_list();
    json_push(sources, SOURCE_SPAN(source, span.start, span.end, {"slot", pictures->slot}, {"index", number}));
    for (size_t f = 0; out.drawn && f < texture.count; f++) {
        const char *frame = numbered ? text("_%02zu", first + f) : "";
        out.paths[f] = text("textures/%s/%04d%s%s%s.png", pictures->pack->id, number, tints, frame, blend ? "_blend" : "");
        for (size_t i = 0; flat && i < pixels; i++) {
            texture.frames[f][4 * i + 3] = 255;
        }
        /* a character of the pack may hold the texture already */
        pack_share(pictures->pack, out.paths[f], png_write(texture.width, texture.height, texture.frames[f]), sources);
    }
    PUSH(&pictures->list, out);
    return out.drawn;
}

/* The bits of a platform actor. A rider halts the way back of one that returns empty. */
enum { PLATFORM_MOVES = 0x4000000, LEAVES_RIDDEN = 0x100, RETURNS_EMPTY = 0x800, RIDER_HALTS = 0x20000 };

Json *lift_leaves(uint32_t word)
{
    uint32_t back = word & (RETURNS_EMPTY | RIDER_HALTS);
    bool known = !(word & ~(uint32_t)(PLATFORM_MOVES | LEAVES_RIDDEN | RETURNS_EMPTY | RIDER_HALTS));
    NEED(known && word & PLATFORM_MOVES && (!back || back == (RETURNS_EMPTY | RIDER_HALTS)), "a platform moves in the unknown way %#x",
         word);
    Json *out = json_list();
    json_push(out, json_text(word & LEAVES_RIDDEN ? "ridden" : "timed"));
    json_push(out, json_text(back ? "empty" : "timed"));
    return out;
}

Doubles level_normals(const Batch *batch)
{
    Vec *facing = mem(batch->corner_count, sizeof *facing);
    for (size_t i = 0; i < batch->corner_count; i++) {
        facing[i] = (Vec){{0, 0, 1}};
    }
    for (size_t f = batch->faces.count; f-- > 0;) { /* the first face is written last */
        const int *corner = batch->faces.items[f].corner;
        Vec across = triangle_normal((Vec[]){batch->corners[corner[0]].position, batch->corners[corner[1]].position,
                                             batch->corners[corner[2]].position});
        across = vec_add(across, (Vec){0}); /* a zero has no sign */
        for (int k = 0; k < 3 && vec_length(across) > 0; k++) {
            facing[corner[k]] = across;
        }
    }
    Doubles out = {0};
    for (size_t i = 0; i < batch->corner_count; i++) {
        Vec normal = vec_length(batch->corners[i].normal) > 0 ? batch->corners[i].normal : facing[i];
        double length = vec_length(normal);
        for (int k = 0; k < 3; k++) {
            PUSH(&out, normal.v[k] / length);
        }
    }
    return out;
}

/* The model of a level under construction. */
typedef struct {
    const LevelPictures *pictures;
    Glb glb;
    Json *materials, *meshes;
    struct {
        const Batch **items;
        size_t count, room;
    } keys;
    Ints objects; /* of each mesh */
} Model;

static int64_t material_of(Model *model, const Batch *batch)
{
    for (size_t i = 0; i < model->keys.count; i++) {
        const Batch *key = model->keys.items[i];
        if (same_skin(key->skin, batch->skin) && key->mirror == batch->mirror && key->double_sided == batch->double_sided &&
            !memcmp(key->colour, batch->colour, 4)) {
            return (int64_t)i;
        }
    }
    PUSH(&model->keys, batch);
    const LevelPicture *picture = level_picture(model->pictures, batch);
    Json *surface = JSON_NEW({"metallicFactor", json_int(0)}, {"roughnessFactor", json_int(1)});
    Json *entry = JSON_NEW({"name", json_text(picture ? text("tex%04d", batch->skin.texture) : "plain")},
                           {"pbrMetallicRoughness", surface});
    if (picture) {
        json_set(entry, "extras", JSON_NEW({"image", json_text(picture->paths[0])},
                                           {"variations", json_texts(picture->paths, picture->count)},
                                           {"frame_ticks", json_int(picture->ticks)},
                                           {"mirror_s", json_bool(batch->mirror)}));
        if (picture->cutout) {
            json_set(entry, "alphaMode", json_text("MASK"));
            json_set(entry, "alphaCutoff", json_float(0.5));
        }
    } else {
        double colour[4];
        for (int k = 0; k < 4; k++) {
            colour[k] = rounded(batch->colour[k] / 255.0, 4);
        }
        json_set(surface, "baseColorFactor", json_floats(colour, 4));
    }
    if (batch->double_sided) {
        json_set(entry, "doubleSided", json_bool(true));
    }
    json_push(model->materials, entry);
    return (int64_t)model->materials->count - 1;
}

static Json *paint_of(Model *model, const Batch *batch)
{
    Doubles paint = {0};
    for (size_t i = 0; i < 3 * batch->corner_count; i++) {
        PUSH(&paint, batch->paint[i / 3].v[i % 3]);
    }
    return glb_add(&model->glb, &paint, "VEC3", FORM_F32, GL_VERTICES);
}

/* A primitive of the same object with the paint of another placement. */
static Json *repainted(Model *model, const Json *held, const Batch *batch)
{
    Json *out = json_copy(held), *attributes = json_copy(json_get(held, "attributes"));
    json_set(attributes, "COLOR_0", paint_of(model, batch));
    json_set(out, "attributes", attributes);
    return out;
}

static Json *primitive_of(Model *model, const Batch *batch)
{
    int64_t material = material_of(model, batch);
    const LevelPicture *picture = level_picture(model->pictures, batch);
    double width = picture ? (double)picture->width : 1, height = picture ? (double)picture->height : 1;
    Doubles positions = {0}, uvs = {0}, indices = {0}, normals = level_normals(batch);
    for (size_t i = 0; i < batch->corner_count; i++) {
        for (int k = 0; k < 3; k++) {
            PUSH(&positions, batch->corners[i].position.v[k]);
        }
        PUSH(&uvs, batch->corners[i].uv[0] / width);
        PUSH(&uvs, batch->corners[i].uv[1] / height);
    }
    for (size_t i = 0; i < 3 * batch->faces.count; i++) {
        PUSH(&indices, batch->faces.items[i / 3].corner[i % 3]);
    }
    Json *attributes = json_object_of(nullptr, 0);
    json_set(attributes, "POSITION", glb_add(&model->glb, &positions, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "NORMAL", glb_add(&model->glb, &normals, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "TEXCOORD_0", glb_add(&model->glb, &uvs, "VEC2", FORM_F32, GL_VERTICES));
    if (batch->paint) {
        json_set(attributes, "COLOR_0", paint_of(model, batch));
    }
    Json *faces = glb_add(&model->glb, &indices, "SCALAR", FORM_U32, GL_INDICES);
    return JSON_NEW({"attributes", attributes}, {"indices", faces}, {"material", json_int(material)});
}

static int64_t mesh_of(Model *model, const PlacedObject *item)
{
    int held = ints_index(&model->objects, item->object);
    bool painted = item->batches.count && item->batches.items[0].paint;
    if (held >= 0 && !painted) {
        return held;
    }
    const Json *like = held >= 0 ? json_get(model->meshes->items[held], "primitives") : nullptr;
    NEED(!like || like->count == item->batches.count, "two placements of the object %d draw different parts", item->object);
    Json *primitives = json_list();
    for (size_t i = 0; i < item->batches.count; i++) {
        const Batch *batch = &item->batches.items[i];
        NEED(painted == (batch->paint != nullptr), "a part of the object %d has no paint", item->object);
        json_push(primitives, like ? repainted(model, like->items[i], batch) : primitive_of(model, batch));
    }
    json_push(model->meshes, JSON_NEW({"name", json_text(text("object%04d", item->object))}, {"primitives", primitives}));
    PUSH(&model->objects, item->object);
    return (int64_t)model->objects.count - 1;
}

/* A placement with its place in the list, which keeps equal ones as they came. */
typedef struct {
    const PlacedObject *item;
    size_t order;
} Turn;

static int by_place(const void *a, const void *b)
{
    const Turn *x = a, *y = b;
    int names = strcmp(x->item->node ? x->item->node : "", y->item->node ? y->item->node : "");
    if (names) {
        return names;
    }
    for (int r = 0; r < 3; r += 2) {
        double p = x->item->matrix.v[r][3], q = y->item->matrix.v[r][3];
        if (p != q) {
            return p < q ? -1 : 1;
        }
    }
    if (x->item->object != y->item->object) {
        return x->item->object < y->item->object ? -1 : 1;
    }
    return x->order < y->order ? -1 : 1;
}

static Json *matrix_columns(const Matrix *matrix)
{
    double out[16];
    for (int i = 0; i < 16; i++) {
        out[i] = i % 4 == 3 ? i == 15 : rounded(matrix->v[i % 4][i / 4], 7) + 0.0;
    }
    return json_floats(out, 16);
}

Bytes level_glb(const PlacedObjects *placed, const LevelPictures *pictures)
{
    Model model = {.pictures = pictures, .glb = glb_new(), .materials = json_list(), .meshes = json_list()};
    Json *nodes = json_list(), *roots = json_list(), *groups = json_list(), *scenes = json_list();
    Turn *order = mem(placed->count, sizeof *order);
    size_t size = 0;
    NEED(placed->count, "the level draws nothing");
    for (size_t i = 0; i < placed->count; i++) {
        order[i] = (Turn){&placed->items[i], i};
    }
    qsort(order, placed->count, sizeof *order, by_place);
    for (size_t i = 0; i < placed->count; i++) {
        const PlacedObject *item = order[i].item;
        Json *node = JSON_NEW({"mesh", json_int(mesh_of(&model, item))}, {"matrix", matrix_columns(&item->matrix)},
                              {"extras", JSON_NEW({"variation", json_int(item->variation)})});
        Json *number = json_int((int64_t)nodes->count);
        if (item->node) {
            json_set(node, "name", json_text(item->node));
            json_push(roots, number);
        } else {
            size_t count = 0;
            for (size_t b = 0; b < item->batches.count; b++) {
                count += item->batches.items[b].corner_count;
            }
            if (!groups->count || size + count > LARGEST_CLUSTER) {
                json_push(groups, json_list());
                size = 0;
            }
            json_push(groups->items[groups->count - 1], number);
            size += count;
        }
        json_push(nodes, node);
    }
    for (size_t i = 0; i < groups->count; i++) {
        json_push(roots, json_int((int64_t)nodes->count));
        json_push(nodes, JSON_NEW({"name", json_text(text("cluster%03zu", i))}, {"children", groups->items[i]}));
    }
    json_push(scenes, JSON_NEW({"nodes", roots}));
    return glb_finish(&model.glb, JSON_NEW({"scene", json_int(0)}, {"scenes", scenes}, {"nodes", nodes},
                                           {"meshes", model.meshes}, {"materials", model.materials}));
}
