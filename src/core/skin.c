#include "core/skin.h"

#include <math.h>

#include "core/files.h"
#include "core/number.h"

/* The game shows a portrait in a square tile, 135 pixels wide on a screen of 1080 lines and 270 on one of 2160. It is drawn on a larger
 * square, and each pixel is the mean of a block of that. */
enum { PORTRAIT = 180, BLOCK = 4, CANVAS = PORTRAIT * BLOCK };

/* The light of a portrait, after those of Rage Wars: a strong lamp on the side that the face looks to, a weak one on the other side,
 * and a glow of amber along the edge. */
static const double AMBIENT = 0.36, KEY = 0.88, FILL = 0.16, GLOW = 0.7;
static const double AMBER[3] = {255, 150, 60};
static const char NUMBERED[] = "move-";

const char *const CLIP_NAMES[16] = {"portrait", "idle_breath", "run",          "run_back", "strafe_left", "strafe_right", "jump",
                                    "climb",    "swim_idle",   "swim_forward", "shoot",    "swing",       "stab",         "throw",
                                    "pain",     "death"};

bool clip_loops(const char *name)
{
    static const char *const once[] = {"jump", "shoot", "swing", "stab", "throw", "pain", "death"};
    return text_index(once, COUNT(once), name) < 0;
}

int joint_index(const char *const *names, size_t count, const char *name)
{
    int out = text_index(names, count, name);
    NEED(out >= 0, "the figure has no joint %s", name);
    return out;
}

const Body *human_bodies(const Masses *m)
{
    Body *out = mem(BODY_COUNT, sizeof *out);
    size_t count = 0;
    out[count++] = (Body){.joint = "pelvis", .anatomy = "root", .mass = m->pelvis, .strength = 0.5};
    out[count++] = (Body){.joint = "chest", .anatomy = "spine", .mass = m->chest, .strength = 0.8};
    out[count++] = (Body){.joint = "head", .anatomy = "neck", .mass = m->head, .strength = 0.5};
    for (const char *side = "lr"; *side; side++) {
        const struct {
            const char *name, *anatomy;
            double mass;
        } rows[] = {{"upper_arm", "shoulder", m->upper_arm}, {"forearm", "elbow", m->forearm}, {"hand", "wrist", m->hand},
                    {"thigh", "hip", m->thigh},              {"shin", "knee", m->shin},        {"foot", "ankle", m->foot}};
        for (size_t i = 0; i < COUNT(rows); i++) {
            out[count++] = (Body){text("%s_%c", rows[i].name, *side), rows[i].anatomy, rows[i].mass, 0.5};
        }
    }
    return out;
}

static Vec turned(Vec v, double scale) { return (Vec){{v.v[0] * scale, v.v[2] * scale, -v.v[1] * scale}}; }

static Place converted(Place place, double metres)
{
    const double *q = place.turn.v;
    return (Place){turned(place.at, metres), {{q[0], q[2], -q[1], q[3]}}};
}

/* One batch in the bind pose: places and normals in the space of the model. */
typedef struct {
    const Batch *batch;
    const Texture *picture; /* or NULL */
    Vec *positions, *normals;
    double (*uvs)[2];
} Part;

static const Texture *picture_of(const Figure *figure, int number)
{
    for (size_t i = 0; i < figure->texture_count; i++) {
        if (figure->textures[i].number == number) {
            return &figure->textures[i].picture;
        }
    }
    NEED(number == NO_TEXTURE, "%s lacks the texture %d", figure->id, number);
    return nullptr;
}

static Part *posed(const Figure *figure, const Place *bind)
{
    Part *out = mem(figure->batches.count, sizeof *out);
    for (size_t i = 0; i < figure->batches.count; i++) {
        const Batch *batch = &figure->batches.items[i];
        Part *part = &out[i];
        *part = (Part){batch, picture_of(figure, batch->skin.texture), mem(batch->corner_count, sizeof(Vec)),
                       mem(batch->corner_count, sizeof(Vec)), mem(batch->corner_count, sizeof *part->uvs)};
        bool sized = part->picture && !figure->fraction_uvs;
        double width = sized ? (double)part->picture->width : 1, height = sized ? (double)part->picture->height : 1;
        for (size_t k = 0; k < batch->corner_count; k++) {
            const Corner *corner = &batch->corners[k];
            Place joint = bind[corner->joint];
            Vec normal = turned(corner->normal, 1);
            double length = vec_length(normal);
            NEED(length != 0, "a vertex has no normal");
            part->positions[k] = vec_add(joint.at, quat_rotate(joint.turn, turned(corner->position, figure->metres)));
            part->normals[k] =
                quat_rotate(joint.turn, (Vec){{normal.v[0] / length, normal.v[1] / length, normal.v[2] / length}});
            part->uvs[k][0] = corner->uv[0] / width;
            part->uvs[k][1] = corner->uv[1] / height;
        }
    }
    return out;
}

static void push_vec(Doubles *out, const double *values, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        PUSH(out, values[i]);
    }
}

Doubles inverse_binds(const Place *bind, size_t count)
{
    Doubles out = {0};
    for (size_t i = 0; i < count; i++) {
        Quat back = quat_inverse(bind[i].turn);
        for (int axis = 0; axis < 3; axis++) {
            Vec unit = {{axis == 0, axis == 1, axis == 2}}, row = quat_rotate(back, unit);
            push_vec(&out, row.v, 3);
            PUSH(&out, 0.0);
        }
        const double *at = bind[i].at.v;
        Vec row = quat_rotate(back, (Vec){{-at[0], -at[1], -at[2]}});
        push_vec(&out, row.v, 3);
        PUSH(&out, 1.0);
    }
    return out;
}

static const char *texture_path(const Pack *pack, int number) { return text("textures/%s/%04d.png", pack->id, number); }

/* The place of the value in the list, which gets it when it is new. */
static int64_t place_in(Json *list, Json *value)
{
    for (size_t i = 0; i < list->count; i++) {
        if (json_equal(list->items[i], value)) {
            return (int64_t)i;
        }
    }
    json_push(list, value);
    return (int64_t)list->count - 1;
}

typedef struct {
    Json *materials, *samplers, *textures;
    const Batch **keys;
    size_t key_count;
    const Ints *numbers; /* of the textures that the model draws */
} Surfaces;

static int64_t material_of(const Pack *pack, Surfaces *s, const Part *part)
{
    const Batch *batch = part->batch;
    for (size_t i = 0; i < s->key_count; i++) {
        const Batch *key = s->keys[i];
        if (key->skin.texture == batch->skin.texture && key->mirror == batch->mirror && !memcmp(key->colour, batch->colour, 4)) {
            return (int64_t)i;
        }
    }
    s->keys[s->key_count++] = batch;
    Json *prim = json_list(), *env = json_list();
    for (int k = 0; k < 4; k++) {
        json_push(prim, json_int(batch->colour[k]));
        json_push(env, json_int(k == 3 ? 255 : 0));
    }
    Json *shade = JSON_NEW({"metallicFactor", json_int(0)}, {"roughnessFactor", json_int(1)});
    Json *extras = JSON_NEW({"prim", prim}, {"env", env});
    Json *material = JSON_NEW({"pbrMetallicRoughness", shade}, {"doubleSided", json_bool(true)}, {"extras", extras});
    if (part->picture) {
        Json *sampler = JSON_NEW({"wrapS", json_int(batch->mirror ? 33648 : 10497)}, {"wrapT", json_int(10497)},
                                 {"magFilter", json_int(9729)});
        Json *entry = JSON_NEW({"source", json_int(ints_index(s->numbers, batch->skin.texture))},
                               {"sampler", json_int(place_in(s->samplers, sampler))});
        const char *path = texture_path(pack, batch->skin.texture);
        json_set(shade, "baseColorTexture", JSON_NEW({"index", json_int(place_in(s->textures, entry))}));
        json_set(extras, "variations", json_texts(&path, 1));
        json_set(extras, "frame_ticks", json_int(0));
        if (has_holes(part->picture->frames[0], part->picture->width * part->picture->height)) {
            json_set(material, "alphaMode", json_text("MASK"));
            json_set(material, "alphaCutoff", json_float(0.5));
        }
    }
    json_push(s->materials, material);
    return (int64_t)s->key_count - 1;
}

static Json *primitive_of(Glb *glb, const Part *part, int64_t material)
{
    const Batch *batch = part->batch;
    Doubles positions = {0}, normals = {0}, uvs = {0}, joints = {0}, weights = {0}, indices = {0};
    for (size_t i = 0; i < batch->corner_count; i++) {
        push_vec(&positions, part->positions[i].v, 3);
        push_vec(&normals, part->normals[i].v, 3);
        push_vec(&uvs, part->uvs[i], 2);
        push_vec(&joints, (double[]){batch->corners[i].joint, 0, 0, 0}, 4);
        push_vec(&weights, (double[]){1, 0, 0, 0}, 4);
    }
    for (size_t i = 0; i < 3 * batch->faces.count; i++) {
        PUSH(&indices, batch->faces.items[i / 3].corner[i % 3]);
    }
    NEED(batch->corner_count, "a batch holds no vertex");
    Json *attributes = json_object_of(nullptr, 0);
    json_set(attributes, "POSITION", glb_add(glb, &positions, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "NORMAL", glb_add(glb, &normals, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "TEXCOORD_0", glb_add(glb, &uvs, "VEC2", FORM_F32, GL_VERTICES));
    json_set(attributes, "JOINTS_0", glb_add(glb, &joints, "VEC4", FORM_U16, GL_VERTICES));
    json_set(attributes, "WEIGHTS_0", glb_add(glb, &weights, "VEC4", FORM_F32, GL_VERTICES));
    Json *faces = glb_add(glb, &indices, "SCALAR", FORM_U16, GL_INDICES);
    return JSON_NEW({"attributes", attributes}, {"indices", faces}, {"material", json_int(material)},
                    {"extras", JSON_NEW({"bone", json_int(batch->corners[0].joint)})});
}

static Json *model_nodes(const Figure *figure, const Place *rest)
{
    Json *nodes = json_list();
    for (size_t i = 0; i < figure->joint_count; i++) {
        Json *node = JSON_NEW({"name", json_text(figure->joints[i])}, {"translation", json_floats(rest[i].at.v, 3)},
                              {"rotation", json_floats(rest[i].turn.v, 4)});
        Json *children = json_list();
        for (size_t k = 0; k < figure->joint_count; k++) {
            if (figure->parents[k] == (int)i) {
                json_push(children, json_int((int64_t)k));
            }
        }
        if (children->count) {
            json_set(node, "children", children);
        }
        json_push(nodes, node);
    }
    json_push(nodes, JSON_NEW({"name", json_text(figure->id)}, {"mesh", json_int(0)}, {"skin", json_int(0)}));
    return nodes;
}

static Json *one_of(Json *value)
{
    Json *out = json_list();
    json_push(out, value);
    return out;
}

static Bytes model_file(const Pack *pack, const Figure *figure, const Part *parts, const Place *bind, const Place *rest)
{
    Glb glb = glb_new();
    Ints numbers = {0};
    for (size_t i = 0; i < figure->batches.count; i++) {
        if (parts[i].picture) {
            PUSH(&numbers, parts[i].batch->skin.texture);
        }
    }
    ints_unique(&numbers);
    Surfaces surfaces = {json_list(), json_list(), json_list(), mem(figure->batches.count, sizeof(Batch *)), 0, &numbers};
    Json *primitives = json_list(), *roots = json_list(), *joints = json_list(), *images = json_list();
    for (size_t i = 0; i < figure->batches.count; i++) {
        int64_t material = material_of(pack, &surfaces, &parts[i]);
        json_push(primitives, primitive_of(&glb, &parts[i], material));
    }
    for (size_t i = 0; i < figure->joint_count; i++) {
        json_push(joints, json_int((int64_t)i));
        if (figure->parents[i] < 0) {
            json_push(roots, json_int((int64_t)i));
        }
    }
    json_push(roots, json_int((int64_t)figure->joint_count));
    Doubles matrices = inverse_binds(bind, figure->joint_count);
    Json *skin = JSON_NEW({"joints", joints}, {"inverseBindMatrices", glb_add(&glb, &matrices, "MAT4", FORM_F32, GL_VERTICES)});
    Json *mesh = JSON_NEW({"name", json_text(figure->id)}, {"primitives", primitives});
    Json *document = JSON_NEW({"scene", json_int(0)}, {"scenes", one_of(JSON_NEW({"nodes", roots}))},
                              {"nodes", model_nodes(figure, rest)}, {"skins", one_of(skin)}, {"meshes", one_of(mesh)},
                              {"materials", surfaces.materials});
    for (size_t i = 0; i < numbers.count; i++) {
        json_push(images, JSON_NEW({"uri", json_text(texture_path(pack, numbers.items[i]))}));
    }
    if (numbers.count) {
        json_set(document, "images", images);
        json_set(document, "textures", surfaces.textures);
        json_set(document, "samplers", surfaces.samplers);
    }
    return glb_finish(&glb, document);
}

typedef struct {
    Vec *items;
    size_t count, room;
} Cloud;

/* The vertices that a joint carries, without what hangs loose from it. */
static Cloud cloud_of(const Figure *figure, const Part *parts, int joint)
{
    Cloud out = {0};
    for (size_t i = 0; i < figure->batches.count; i++) {
        for (size_t k = 0; k < parts[i].batch->corner_count; k++) {
            const Corner *corner = &parts[i].batch->corners[k];
            if (corner->joint == joint && !corner->loose) {
                PUSH(&out, parts[i].positions[k]);
            }
        }
    }
    return out;
}

static void cloud_box(const Cloud *cloud, double low[static 3], double high[static 3])
{
    NEED(cloud->count, "a part of the figure has no vertex");
    for (size_t i = 0; i < cloud->count; i++) {
        for (int k = 0; k < 3; k++) {
            double value = cloud->items[i].v[k];
            low[k] = !i || value < low[k] ? value : low[k];
            high[k] = !i || value > high[k] ? value : high[k];
        }
    }
}

static Vec box_centre(const Cloud *cloud)
{
    double low[3], high[3];
    cloud_box(cloud, low, high);
    return (Vec){{(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2}};
}

/* The joints as the figure stands straight, the five sockets and the mask of the body that aims. A socket has the axes of the
 * model in the bind pose. */
static Json *rig_file(const Figure *figure, const Part *parts, const Place *bind, const Place *stance)
{
    int hand = joint_index(figure->joints, figure->joint_count, figure->hand);
    int head = joint_index(figure->joints, figure->joint_count, figure->head);
    int chest = joint_index(figure->joints, figure->joint_count, figure->chest);
    Cloud chest_cloud = cloud_of(figure, parts, chest), head_cloud = cloud_of(figure, parts, head);
    Vec grip = bind[hand].at, middle = box_centre(&chest_cloud);
    const struct {
        const char *name;
        int joint;
        Vec at;
    } mounts[] = {{"tag_weapon", hand, grip},
                  {"tag_muzzle", hand, vec_add(grip, (Vec){{0, 0, 0.35}})},
                  {"tag_head", head, box_centre(&head_cloud)},
                  {"tag_chest", chest, middle},
                  {"tag_flag", chest, vec_add(middle, (Vec){{0, 0, -0.2}})}};
    Json *joints = json_list(), *sockets = json_list(), *masks = json_list();
    for (size_t i = 0; i < figure->joint_count; i++) {
        json_push(joints, JSON_NEW({"name", json_text(figure->joints[i])}, {"parent", json_int(figure->parents[i])},
                                   {"position", json_floats(stance[i].at.v, 3)},
                                   {"rotation", json_floats(stance[i].turn.v, 4)}));
    }
    for (size_t i = 0; i < COUNT(mounts); i++) {
        Quat back = quat_inverse(bind[mounts[i].joint].turn);
        Vec at = quat_rotate(back, vec_minus(mounts[i].at, bind[mounts[i].joint].at));
        json_push(sockets, JSON_NEW({"name", json_text(mounts[i].name)}, {"joint", json_text(figure->joints[mounts[i].joint])},
                                    {"position", json_floats(at.v, 3)}, {"rotation", json_floats(back.v, 4)}));
    }
    json_push(masks, JSON_NEW({"name", json_text("upper")}, {"joints", json_texts(figure->upper, figure->upper_count)}));
    return JSON_NEW({"schema", json_text("motech.rig/1")}, {"joints", joints}, {"sockets", sockets}, {"masks", masks});
}

/* The place in the list of the nearest listed joint above a joint, or -1. */
static int body_above(const Figure *figure, const Ints *listed, int joint)
{
    int above = figure->parents[joint];
    while (above >= 0 && ints_index(listed, above) < 0) {
        above = figure->parents[above];
    }
    return above >= 0 ? ints_index(listed, above) : -1;
}

/* The bodies with their anatomy. The game gives each one a box around the skin that it carries, so no size stands here. A body
 * with no vertex of its own and no body below it has no length, which the game refuses, so it is left out. */
static Json *ragdoll_file(const Figure *figure, const Part *parts)
{
    Ints listed = {0}, kept = {0}, order = {0};
    for (size_t i = 0; i < figure->body_count; i++) {
        PUSH(&listed, joint_index(figure->joints, figure->joint_count, figure->bodies[i].joint));
    }
    for (size_t i = 0; i < listed.count; i++) {
        bool carries = cloud_of(figure, parts, listed.items[i]).count > 0;
        for (size_t k = 0; k < listed.count; k++) {
            carries = carries || (k != i && body_above(figure, &listed, listed.items[k]) == (int)i);
        }
        if (carries) {
            PUSH(&kept, (int)i);
            PUSH(&order, listed.items[i]);
        }
    }
    Json *joints = json_list();
    for (size_t i = 0; i < kept.count; i++) {
        const Body *body = &figure->bodies[kept.items[i]];
        json_push(joints, JSON_NEW({"bone", json_text(body->joint)},
                                   {"parent", json_int(body_above(figure, &order, order.items[i]))},
                                   {"anatomy", json_text(body->anatomy)}, {"mass", json_tidy(body->mass)},
                                   {"strength", json_tidy(body->strength)}));
    }
    return JSON_NEW({"schema", json_text("motech.ragdoll/1")}, {"joints", joints});
}

/* The clips with a name in their order, then those that go by the number of their source. */
static Bytes clips_file(const Figure *figure, const char *tracks, Json **listing, Texts *moves)
{
    Buffer out = {0};
    Json *rows = json_list();
    put_text(&out, "MTCL");
    put_le32(&out, 1);
    put_le32(&out, (uint32_t)figure->joint_count);
    put_le32(&out, (uint32_t)figure->clip_count);
    for (size_t n = 0; n <= COUNT(CLIP_NAMES); n++) {
        for (size_t i = 0; i < figure->clip_count; i++) {
            const FigureClip *clip = &figure->clips[i];
            if (n < COUNT(CLIP_NAMES) ? strcmp(clip->name, CLIP_NAMES[n]) : strncmp(clip->name, NUMBERED, strlen(NUMBERED))) {
                continue;
            }
            PUSH(moves, clip->name);
            json_push(rows, JSON_NEW({"name", json_text(clip->name)}, {"source_clip", json_int(clip->source)},
                                     {"frames", json_int((int64_t)clip->frames.count)}, {"rate", json_int(CLIP_RATE)},
                                     {"loop", json_bool(clip_loops(clip->name))}, {"offset", json_int((int64_t)out.size)}));
            for (size_t f = 0; f < clip->frames.count * figure->joint_count; f++) {
                Place place = converted(clip->frames.items[f / figure->joint_count][f % figure->joint_count], figure->metres);
                for (int k = 0; k < 7; k++) {
                    put_f32(&out, k < 3 ? place.at.v[k] : place.turn.v[k - 3]);
                }
            }
        }
    }
    NEED(rows->count == figure->clip_count, "%s has a clip of an unknown name", figure->id);
    *listing = JSON_NEW({"schema", json_text("motech.clips/1")}, {"tracks", json_text(tracks)},
                        {"joints", json_int((int64_t)figure->joint_count)}, {"clips", rows});
    return bytes_of(&out);
}

/* The pixels of an icon with the depth of what each shows. */
typedef struct {
    uint8_t *rgba;
    double *depth;
    double scale, middle[2];
    double side; /* where the strong lamp stands: 1 at the right of the picture, -1 at the left */
} Canvas;

static double weighed(const double weights[static 3], double a, double b, double c)
{
    return total((double[]){weights[0] * a, weights[1] * b, weights[2] * c}, 3);
}

/* The two texels beside a place along one side of a picture, and the share of the second one. */
typedef struct {
    size_t texel[2];
    double share;
} Beside;

/* A face whose corners all lie in the picture holds at its edge. Any other one repeats the picture, or turns it at each edge. */
static Beside beside(const Part *part, const int *face, const double weights[static 3], int axis, size_t size)
{
    double low = INFINITY, high = -INFINITY;
    for (int i = 0; i < 3; i++) {
        low = fmin(low, part->uvs[face[i]][axis]);
        high = fmax(high, part->uvs[face[i]][axis]);
    }
    bool mirror = !axis && part->batch->mirror, inside = low > -1e-3 && high < 1 + 1e-3;
    double at = weighed(weights, part->uvs[face[0]][axis], part->uvs[face[1]][axis], part->uvs[face[2]][axis]);
    at = mirror ? 1 - fabs(modulo(at, 2) - 1) : inside ? at : modulo(at, 1);
    double place = at * (double)size - 0.5, first = floor(place);
    Beside out = {.share = place - first};
    for (int i = 0; i < 2; i++) {
        long texel = (long)first + i, last = (long)size - 1;
        long held = texel < 0 ? 0 : texel > last ? last : texel;
        out.texel[i] = (size_t)(mirror || inside ? held : (texel + last + 1) % (last + 1));
    }
    return out;
}

/* The colour and the alpha at a place of a face, smooth between the texels. A clear texel gives no colour. */
static void colour_at(const Part *part, const int *face, const double weights[static 3], double out[static 4])
{
    if (!part->picture) {
        for (int k = 0; k < 4; k++) {
            out[k] = part->batch->colour[k];
        }
        return;
    }
    const Beside across = beside(part, face, weights, 0, part->picture->width), down = beside(part, face, weights, 1, part->picture->height);
    double sums[4] = {0};
    for (int i = 0; i < 4; i++) {
        const uint8_t *texel = part->picture->frames[0] + 4 * (down.texel[i / 2] * part->picture->width + across.texel[i % 2]);
        double share = (i % 2 ? across.share : 1 - across.share) * (i / 2 ? down.share : 1 - down.share) * texel[3];
        sums[3] += share;
        for (int k = 0; k < 3; k++) {
            sums[k] += share * texel[k];
        }
    }
    for (int k = 0; k < 3; k++) {
        out[k] = sums[3] > 0 ? sums[k] / sums[3] : 0;
    }
    out[3] = sums[3];
}

/* Lights a colour that faces along a normal of any length. */
static void put_lit(uint8_t *pixel, const double *colour, Vec normal, double side)
{
    double length = vec_length(normal);
    Vec facing = length > 0 ? vec_scaled(normal, 1 / length) : (Vec){{0, 0, 1}};
    double lit = AMBIENT + KEY * fmax(vec_dot(facing, (Vec){{0.5 * side, 0.5, 0.7071}}), 0) +
                 FILL * fmax(vec_dot(facing, (Vec){{-0.8 * side, 0.1, 0.59}}), 0);
    double edge = 1 - fmin(fabs(facing.v[2]), 1), third = edge * edge * edge, glow = GLOW * third * third * edge;
    for (int k = 0; k < 3; k++) {
        pixel[k] = (uint8_t)fmin(colour[k] * lit + AMBER[k] * glow, 255);
    }
    pixel[3] = 255;
}

static void draw_face(Canvas *canvas, const Part *part, const int *face)
{
    double x[3], y[3], z[3];
    for (int i = 0; i < 3; i++) {
        const double *at = part->positions[face[i]].v;
        x[i] = (at[0] - canvas->middle[0]) * canvas->scale + CANVAS / 2.0;
        y[i] = CANVAS / 2.0 - (at[1] - canvas->middle[1]) * canvas->scale;
        z[i] = at[2];
    }
    double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (fabs(area) < 1e-9) {
        return;
    }
    int left = (int)fmin(fmin(x[0], x[1]), x[2]), right = (int)fmax(fmax(x[0], x[1]), x[2]);
    int top = (int)fmin(fmin(y[0], y[1]), y[2]), bottom = (int)fmax(fmax(y[0], y[1]), y[2]);
    for (int row = top < 0 ? 0 : top; row <= bottom && row < CANVAS; row++) {
        for (int column = left < 0 ? 0 : left; column <= right && column < CANVAS; column++) {
            double px = column + 0.5, py = row + 0.5;
            double b = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / area;
            double c = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / area;
            double weights[3] = {1 - b - c, b, c};
            size_t pixel = (size_t)(row * CANVAS + column);
            if (fmin(fmin(weights[0], b), c) < -1e-6) {
                continue;
            }
            double depth = weighed(weights, z[0], z[1], z[2]), colour[4];
            if (depth <= canvas->depth[pixel]) {
                continue;
            }
            colour_at(part, face, weights, colour);
            if (colour[3] < 128) {
                continue;
            }
            Vec normal = {0};
            for (int i = 0; i < 3; i++) {
                normal = vec_add(normal, vec_scaled(part->normals[face[i]], weights[i]));
            }
            canvas->depth[pixel] = depth;
            put_lit(canvas->rgba + 4 * pixel, colour, normal, canvas->side);
        }
    }
}

static Canvas canvas_of(double scale, double x, double y, double side)
{
    Canvas out = {mem(CANVAS * CANVAS, 4), mem(CANVAS * CANVAS, sizeof(double)), scale, {x, y}, side};
    for (size_t i = 0; i < CANVAS * CANVAS; i++) {
        out.depth[i] = -INFINITY;
    }
    return out;
}

/* From the first to behind the last line that holds the share of what the fullest one holds. */
static void full_lines(const int counts[static CANVAS], double share, int out[static 2])
{
    int most = 0;
    for (int i = 0; i < CANVAS; i++) {
        most = counts[i] > most ? counts[i] : most;
    }
    NEED(most > 0, "the head to frame shows nothing");
    out[0] = CANVAS;
    out[1] = 0;
    for (int i = 0; i < CANVAS; i++) {
        if (counts[i] >= share * most) {
            out[0] = i < out[0] ? i : out[0];
            out[1] = i + 1;
        }
    }
}

/* The frame of the face. A column counts as the head when it holds half as much of it as the fullest one, which leaves out feathers,
 * braids and rims. The frame leaves room at both sides of them and under the chin, so a tall hat or crown runs out of it. */
static Canvas face_canvas(const Figure *figure, const Part *parts, int head, const Framing *face)
{
    static const double SIDE = 0.5, CHIN = 0.25; /* shares of the fullest column and row */
    static const double WIDTH = 0.64, UNDER = 0.14; /* the head and the room under the chin in shares of the frame */
    Cloud cloud = cloud_of(figure, parts, head);
    double low[3], high[3];
    cloud_box(&cloud, low, high);
    double extent = fmax(high[0] - low[0], high[1] - low[1]);
    NEED(extent > 0, "the points to frame have no size");
    Canvas whole = canvas_of(CANVAS / extent, (low[0] + high[0]) / 2, (low[1] + high[1]) / 2, 1);
    for (size_t i = 0; i < figure->batches.count; i++) {
        const Batch *batch = parts[i].batch;
        for (size_t f = 0; f < batch->faces.count; f++) {
            const int *corner = batch->faces.items[f].corner;
            bool held = true;
            for (int k = 0; k < 3; k++) {
                held = held && batch->corners[corner[k]].joint == head && !batch->corners[corner[k]].loose;
            }
            if (held) {
                draw_face(&whole, &parts[i], corner);
            }
        }
    }
    int columns[CANVAS] = {0}, rows[CANVAS] = {0}, across[2], down[2];
    for (int i = 0; i < CANVAS * CANVAS; i++) {
        columns[i % CANVAS] += whole.rgba[4 * i + 3] > 0;
    }
    full_lines(columns, SIDE, across);
    for (int i = 0; i < CANVAS * CANVAS; i++) {
        rows[i / CANVAS] += i % CANVAS >= across[0] && i % CANVAS < across[1] && whole.rgba[4 * i + 3] > 0;
    }
    full_lines(rows, CHIN, down);
    double side = (across[1] - across[0]) / WIDTH;
    double x = (across[0] + across[1]) / 2.0 + face->right * side;
    double y = fmax((down[0] + down[1]) / 2.0, down[1] + (UNDER - 0.5) * side) - face->up * side;
    return canvas_of(whole.scale * CANVAS / side * face->zoom, whole.middle[0] + (x - CANVAS / 2.0) / whole.scale,
                     whole.middle[1] - (y - CANVAS / 2.0) / whole.scale, face->yaw < 0 ? -1 : 1);
}

/* Whether each joint belongs to an arm with its shoulder. */
static const bool *arms_of(const Figure *figure)
{
    bool *out = mem(figure->joint_count, sizeof *out);
    for (size_t i = 0; i < figure->joint_count; i++) {
        const char *name = figure->joints[i];
        out[i] = !strncmp(name, "clavicle_", strlen("clavicle_")) || !strncmp(name, "upper_arm_", strlen("upper_arm_")) ||
                 (figure->parents[i] >= 0 && out[figure->parents[i]]);
    }
    return out;
}

/* The parts of the figure after it turns to the side, nods and leans as its framing says. */
static const Part *turned_parts(const Figure *figure, const Part *parts, const Framing *face)
{
    double side = face->yaw * (M_PI / 180) / 2, nod = face->pitch * (M_PI / 180) / 2, lean = face->roll * (M_PI / 180) / 2;
    Quat turn = quat_multiply((Quat){{sin(nod), 0, 0, cos(nod)}}, (Quat){{0, sin(side), 0, cos(side)}});
    turn = quat_multiply((Quat){{0, 0, sin(lean), cos(lean)}}, turn);
    Part *out = mem(figure->batches.count, sizeof *out);
    for (size_t i = 0; i < figure->batches.count; i++) {
        size_t count = parts[i].batch->corner_count;
        out[i] = parts[i];
        out[i].positions = mem(count, sizeof(Vec));
        out[i].normals = mem(count, sizeof(Vec));
        for (size_t k = 0; k < count; k++) {
            out[i].positions[k] = quat_rotate(turn, parts[i].positions[k]);
            out[i].normals[k] = quat_rotate(turn, parts[i].normals[k]);
        }
    }
    return out;
}

/* The canvas at the size of a portrait. A pixel has the mean colour of what its block shows, and is as solid as the block is full. */
static Bytes portrait_file(const Canvas *canvas)
{
    uint8_t *out = mem(PORTRAIT * PORTRAIT, 4);
    for (int i = 0; i < PORTRAIT * PORTRAIT; i++) {
        int sums[3] = {0}, count = 0;
        for (int k = 0; k < BLOCK * BLOCK; k++) {
            int row = i / PORTRAIT * BLOCK + k / BLOCK, column = i % PORTRAIT * BLOCK + k % BLOCK;
            const uint8_t *pixel = canvas->rgba + 4 * (row * CANVAS + column);
            if (pixel[3]) {
                count++;
                for (int c = 0; c < 3; c++) {
                    sums[c] += pixel[c];
                }
            }
        }
        for (int c = 0; count && c < 3; c++) {
            out[4 * i + c] = (uint8_t)(sums[c] / count);
        }
        out[4 * i + 3] = (uint8_t)(255 * count / (BLOCK * BLOCK));
    }
    return png_write(PORTRAIT, PORTRAIT, out);
}

/* The parts turned as the framing says, framed on the face and lit by their normals. An arm that the pose holds before the face is left
 * out. */
static Bytes icon_file(const Figure *figure, const Part *bound)
{
    static const Framing plain = {.zoom = 1};
    const Framing *face = figure->face ? figure->face : &plain;
    const Part *shown = bound;
    if (figure->still) {
        Place *still = mem(figure->joint_count, sizeof *still);
        for (size_t i = 0; i < figure->joint_count; i++) {
            still[i] = converted(figure->still[i], figure->metres);
        }
        shown = posed(figure, world_of(figure->parents, still, figure->joint_count));
    }
    const Part *parts = turned_parts(figure, shown, face);
    int head = joint_index(figure->joints, figure->joint_count, figure->head);
    Canvas canvas = face_canvas(figure, parts, head, face);
    Cloud cloud = cloud_of(figure, parts, head);
    const bool *arms = arms_of(figure);
    double front = box_centre(&cloud).v[2];
    for (size_t i = 0; i < figure->batches.count; i++) {
        const Batch *batch = parts[i].batch;
        for (size_t f = 0; f < batch->faces.count; f++) {
            const int *corner = batch->faces.items[f].corner;
            bool arm = false, before = false;
            for (int k = 0; k < 3; k++) {
                arm = arm || arms[batch->corners[corner[k]].joint];
                before = before || parts[i].positions[corner[k]].v[2] > front;
            }
            if (!arm || !before) {
                draw_face(&canvas, &parts[i], corner);
            }
        }
    }
    return portrait_file(&canvas);
}

Place *still_of(const char *id, const Framing *face, const Poses *frames, size_t joints)
{
    NEED(face->frame >= 0 && (size_t)face->frame < frames->count, "%s: the clip %d has %zu frames, and the portrait takes the frame %d", id,
         face->clip, frames->count, face->frame);
    Place *out = mem(joints, sizeof *out);
    memcpy(out, frames->items[face->frame], joints * sizeof *out);
    return out;
}

double figure_lowest(const Figure *figure)
{
    Place *rest = mem(figure->joint_count, sizeof *rest);
    for (size_t i = 0; i < figure->joint_count; i++) {
        rest[i] = converted(figure->rest[i], figure->metres);
    }
    const Part *parts = posed(figure, world_of(figure->parents, rest, figure->joint_count));
    double out = INFINITY;
    for (size_t i = 0; i < figure->batches.count; i++) {
        for (size_t k = 0; k < parts[i].batch->corner_count; k++) {
            out = fmin(out, parts[i].positions[k].v[1]);
        }
    }
    return out;
}

static const Place *first_idle(const Figure *figure)
{
    for (size_t i = 0; i < figure->clip_count; i++) {
        if (!strcmp(figure->clips[i].name, "idle_breath") && figure->clips[i].frames.count) {
            return figure->clips[i].frames.items[0];
        }
    }
    fail("%s has no idle clip to take its bind pose from", figure->id);
}

/* Moves the vertices of a joint against a move of its pivot. */
static void shift_vertices(Batches *batches, int joint, Vec shift)
{
    for (size_t i = 0; i < batches->count; i++) {
        for (size_t k = 0; k < batches->items[i].corner_count; k++) {
            Corner *corner = &batches->items[i].corners[k];
            if (corner->joint == joint) {
                corner->position = vec_minus(corner->position, shift);
            }
        }
    }
}

/* Moves the pivot of the stray joint to the mirror of where its twin hangs on its parent, at the first idle frame. The vertices
 * move the other way, so the figure looks as before. The pivot keeps its turn. */
static void repivot(Figure *figure)
{
    int joint = joint_index(figure->joints, figure->joint_count, figure->stray);
    int other = joint_index(figure->joints, figure->joint_count, figure->twin);
    for (size_t i = 0; i < figure->joint_count; i++) {
        NEED(figure->parents[i] != joint, "%s: %s carries other joints, so its pivot may not move", figure->id, figure->stray);
    }
    const Place *idle = first_idle(figure);
    Vec mirror = {{-idle[other].at.v[0], idle[other].at.v[1], idle[other].at.v[2]}};
    Vec shift = quat_rotate(quat_inverse(idle[joint].turn), vec_minus(mirror, idle[joint].at));
    for (size_t i = 0; i < figure->clip_count; i++) {
        bool shared = false; /* two clips may share their frames */
        for (size_t k = 0; k < i; k++) {
            shared = shared || figure->clips[k].frames.items == figure->clips[i].frames.items;
        }
        for (size_t f = 0; !shared && f < figure->clips[i].frames.count; f++) {
            Place *place = &figure->clips[i].frames.items[f][joint];
            place->at = vec_add(place->at, quat_rotate(place->turn, shift));
        }
    }
    if (figure->still) {
        Place *place = &figure->still[joint];
        place->at = vec_add(place->at, quat_rotate(place->turn, shift));
    }
    shift_vertices(&figure->batches, joint, shift);
    for (size_t i = 0; i < figure->costume_count; i++) {
        shift_vertices(&figure->costumes[i].batches, joint, shift);
    }
}

/* Gives the vertices of an upper arm that lie behind its pivot to the chest. A figure binds a vertex to one joint. The top ring
 * of an arm then swings up out of the torso when the arm goes back, and shows as a loose shell over the shoulder. On the chest
 * the ring stays put and the arm stretches from it. */
static void keep_shoulder(const Figure *figure, Batches *batches)
{
    const Place *pose = figure->rest ? figure->rest : first_idle(figure);
    const Place *bind = world_of(figure->parents, pose, figure->joint_count);
    int chest = joint_index(figure->joints, figure->joint_count, figure->chest);
    int arm = joint_index(figure->joints, figure->joint_count, text("upper_arm_%s", figure->shoulder));
    Vec bone = pose[joint_index(figure->joints, figure->joint_count, text("forearm_%s", figure->shoulder))].at;
    Quat back = quat_inverse(bind[chest].turn), across = quat_multiply(back, bind[arm].turn);
    for (size_t i = 0; i < batches->count; i++) {
        for (size_t k = 0; k < batches->items[i].corner_count; k++) {
            Corner *corner = &batches->items[i].corners[k];
            const double *at = corner->position.v;
            double along[3] = {at[0] * bone.v[0], at[1] * bone.v[1], at[2] * bone.v[2]};
            if (corner->joint == arm && total(along, 3) < 0) {
                Vec place = vec_add(bind[arm].at, quat_rotate(bind[arm].turn, corner->position));
                corner->joint = chest;
                corner->position = quat_rotate(back, vec_minus(place, bind[chest].at));
                corner->normal = quat_rotate(across, corner->normal);
            }
        }
    }
}

/* The figure as it stands straight, in the space of the pack. The joints keep the way to their parent that they rest with. */
static const Place *stance_of(const Figure *figure, const Place *rest)
{
    Place *out = mem(figure->joint_count, sizeof *out);
    for (size_t i = 0; i < figure->joint_count; i++) {
        Quat turn = figure->faces_back && figure->parents[i] < 0 ? (Quat){{0, 1, 0, 0}} : NO_TURN;
        out[i] = figure->stance ? converted(figure->stance[i], figure->metres) : (Place){rest[i].at, turn};
    }
    return out;
}

static void write_textures(Pack *pack, const Figure *figure, Json *sources)
{
    for (size_t i = 0; i < figure->texture_count; i++) {
        const Texture *picture = &figure->textures[i].picture;
        NEED(picture->count == 1, "texture %d has %zu frames, and a figure draws one", figure->textures[i].number, picture->count);
        /* an arena of the same pack may hold the texture already */
        pack_share(pack, texture_path(pack, figure->textures[i].number),
                   png_write(picture->width, picture->height, picture->frames[0]), sources);
    }
}

static bool same_picture(const Texture *a, const Texture *b)
{
    return a->width == b->width && a->height == b->height && !memcmp(a->frames[0], b->frames[0], 4 * a->width * a->height);
}

Costume costume_of(const Figure *figure, const char *id, const char *title, const Texture *pictures, int number)
{
    enum { APART = 10000 }; /* more than a cartridge has textures */
    FigureTexture *textures = mem(figure->texture_count, sizeof *textures);
    Batches batches = {0};
    size_t changed = 0;
    for (size_t i = 0; i < figure->batches.count; i++) {
        Batch batch = figure->batches.items[i];
        batch.corners = mem(batch.corner_count, sizeof *batch.corners);
        memcpy(batch.corners, figure->batches.items[i].corners, batch.corner_count * sizeof *batch.corners);
        PUSH(&batches, batch);
    }
    for (int moved = 0; moved < 2; moved++) { /* the kept ones first, so the numbers rise */
        for (size_t i = 0; i < figure->texture_count; i++) {
            const FigureTexture *under = &figure->textures[i];
            const bool same = same_picture(&under->picture, &pictures[i]);
            if (same == (moved > 0)) {
                continue;
            }
            NEED(under->number >= 0 && under->number < APART, "%s: the texture %d has no room for further looks", figure->id, under->number);
            const int own = same ? under->number : under->number + APART * number;
            for (size_t k = 0; k < batches.count; k++) {
                if (figure->batches.items[k].skin.texture == under->number) {
                    batches.items[k].skin.texture = own;
                }
            }
            textures[changed++] = (FigureTexture){own, pictures[i]};
        }
    }
    return (Costume){.id = id, .title = title, .batches = batches, .textures = textures, .texture_count = changed};
}

/* The model and the portrait of each further look, and their list. models gets the path of each model. */
static void write_costumes(Pack *pack, const Figure *figure, const Place *bind, const Place *rest, const char **models, Json *sources)
{
    Json *rows = json_list();
    for (size_t i = 0; i < figure->costume_count; i++) {
        const Costume *costume = &figure->costumes[i];
        for (size_t k = 0; k < i; k++) {
            NEED(strcmp(figure->costumes[k].id, costume->id), "%s has two looks named %s", figure->id, costume->id);
        }
        Figure worn = *figure;
        worn.batches = costume->batches;
        worn.textures = costume->textures;
        worn.texture_count = costume->texture_count;
        write_textures(pack, &worn, sources);
        const Part *parts = posed(&worn, bind);
        const char *model = text("models/%s/%s_%s.glb", pack->id, figure->id, costume->id);
        const char *portrait = text("images/%s/%s_%s.png", pack->id, figure->id, costume->id);
        pack_add(pack, model, model_file(pack, &worn, parts, bind, rest), json_copy(sources));
        pack_add(pack, portrait, icon_file(&worn, parts), json_copy(sources));
        models[i] = model;
        json_push(rows, JSON_NEW({"id", json_text(costume->id)}, {"title", json_text(costume->title)}, {"model", json_text(model)},
                                 {"portrait", json_text(portrait)}));
    }
    if (rows->count) {
        pack_add(pack, text("data/%s/%s/skins.json", pack->id, figure->id),
                 json_write(JSON_NEW({"schema", json_text("motech.skins/1")}, {"skins", rows}), false), json_copy(sources));
    }
}

Fighter figure_write(Pack *pack, Figure *figure, Json *sources)
{
    if (figure->stray) {
        repivot(figure);
    }
    if (figure->shoulder) {
        keep_shoulder(figure, &figure->batches);
        for (size_t i = 0; i < figure->costume_count; i++) {
            keep_shoulder(figure, &figure->costumes[i].batches);
        }
    }
    const Place *pose = figure->rest ? figure->rest : first_idle(figure);
    Place *rest = mem(figure->joint_count, sizeof *rest);
    for (size_t i = 0; i < figure->joint_count; i++) {
        rest[i] = converted(pose[i], figure->metres);
    }
    const Place *bind = world_of(figure->parents, rest, figure->joint_count);
    const Part *parts = posed(figure, bind);
    write_textures(pack, figure, sources);
    const char *base = text("data/%s/%s", pack->id, figure->id);
    Fighter out = {.id = figure->id, .title = figure->title, .model = text("models/%s/%s.glb", pack->id, figure->id),
                   .portrait = text("images/%s/%s.png", pack->id, figure->id)};
    Json *listing;
    const char *tracks = text("%s/clips.bin", base);
    Bytes clips = clips_file(figure, tracks, &listing, &out.moves);
    pack_add(pack, out.model, model_file(pack, figure, parts, bind, rest), json_copy(sources));
    pack_add(pack, text("%s/rig.json", base), json_write(rig_file(figure, parts, bind, stance_of(figure, rest)), false), json_copy(sources));
    const char **models = mem(figure->costume_count + 1, sizeof *models);
    models[0] = out.model;
    write_costumes(pack, figure, bind, rest, models + 1, sources);
    gibs_add(pack, figure->id, models, figure->costume_count + 1, figure->cuts, json_copy(sources));
    pack_add(pack, text("%s/ragdoll.json", base), json_write(ragdoll_file(figure, parts), false), sources);
    pack_add(pack, tracks, clips, json_copy(sources));
    pack_add(pack, text("%s/clips.json", base), json_write(listing, false), json_copy(sources));
    pack_add(pack, out.portrait, icon_file(figure, parts), sources);
    return out;
}
