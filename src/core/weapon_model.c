#include "core/weapon_model.h"

#include <math.h>

#include "core/files.h"
#include "core/number.h"
#include "core/skin.h"

static Vec turned(Vec v, double scale) { return (Vec){{v.v[0] * scale, v.v[2] * scale, -v.v[1] * scale}}; }

Place weapon_place(Place place, double metres)
{
    const double *q = place.turn.v;
    return (Place){turned(place.at, metres), {{q[0], q[2], -q[1], q[3]}}};
}

static Batch copy_of(const Batch *batch)
{
    Batch out = *batch;
    out.corners = mem(batch->corner_count, sizeof *out.corners);
    memcpy(out.corners, batch->corners, batch->corner_count * sizeof *out.corners);
    return out;
}

WeaponMesh weapon_mesh(const char *name, const Batches *batches, const char *const *joints, const int *parents, size_t joint_count,
                       const Place *rest, double metres, LevelPictures *pictures)
{
    WeaponMesh out = {.name = name, .joints = joints, .parents = parents, .joint_count = joint_count};
    for (size_t i = 0; i < batches->count; i++) {
        if (!level_picture_add(pictures, &batches->items[i])) {
            continue;
        }
        Batch batch = copy_of(&batches->items[i]);
        for (size_t k = 0; k < batch.corner_count; k++) {
            Corner *corner = &batch.corners[k];
            NEED(!joint_count || (size_t)corner->joint < joint_count, "%s: a corner names the joint %d of %zu", name, corner->joint,
                 joint_count);
            corner->position = turned(corner->position, metres);
            corner->normal = turned(corner->normal, 1);
        }
        PUSH(&out.batches, batch);
    }
    NEED(out.batches.count, "%s draws nothing", name);
    Place *places = mem(joint_count, sizeof *places);
    for (size_t i = 0; i < joint_count; i++) {
        places[i] = weapon_place(rest[i], metres);
    }
    out.rest = places;
    return out;
}

Place weapon_mirrored(Place place)
{
    const double *at = place.at.v, *q = place.turn.v;
    return (Place){{{-at[0], at[1], at[2]}}, {{q[0], -q[1], -q[2], q[3]}}};
}

void weapon_mirror(WeaponMesh *mesh)
{
    for (size_t i = 0; i < mesh->batches.count; i++) {
        Batch *batch = &mesh->batches.items[i];
        for (size_t k = 0; k < batch->corner_count; k++) {
            batch->corners[k].position.v[0] *= -1;
            batch->corners[k].normal.v[0] *= -1;
        }
        Faces round = {0};
        for (size_t k = 0; k < batch->faces.count; k++) {
            const int *corner = batch->faces.items[k].corner;
            PUSH(&round, (Face){{corner[0], corner[2], corner[1]}});
        }
        batch->faces = round;
    }
    Place *rest = mem(mesh->joint_count, sizeof *rest);
    for (size_t i = 0; i < mesh->joint_count; i++) {
        rest[i] = weapon_mirrored(mesh->rest[i]);
    }
    mesh->rest = rest;
}

static bool is_dropped(const WeaponArms *arms, int joint) { return arms && joint < 32 && arms->joints >> joint & 1; }

static bool is_arm(const WeaponArms *arms, const Batch *batch)
{
    if (!arms) {
        return false;
    }
    bool out = batch->skin.texture == NO_TEXTURE && batch->colour[3] < 255;
    for (size_t i = 0; i < arms->picture_count; i++) {
        out = out || batch->skin.texture == arms->pictures[i];
    }
    return out;
}

WeaponMesh weapon_still(const WeaponMesh *mesh, const WeaponArms *arms)
{
    WeaponMesh out = {.name = mesh->name};
    for (size_t i = 0; i < mesh->batches.count; i++) {
        if (is_arm(arms, &mesh->batches.items[i])) {
            continue;
        }
        Batch batch = copy_of(&mesh->batches.items[i]);
        Faces kept = {0};
        for (size_t f = 0; f < batch.faces.count; f++) {
            if (!is_dropped(arms, batch.corners[batch.faces.items[f].corner[0]].joint)) {
                PUSH(&kept, batch.faces.items[f]);
            }
        }
        if (!kept.count) {
            continue;
        }
        /* only the corners that a kept face names stay */
        int *place = mem(batch.corner_count, sizeof *place);
        memset(place, -1, batch.corner_count * sizeof *place);
        Corner *corners = mem(batch.corner_count, sizeof *corners);
        size_t count = 0;
        for (size_t k = 0; k < 3 * kept.count; k++) {
            int *corner = &kept.items[k / 3].corner[k % 3];
            if (place[*corner] < 0) {
                place[*corner] = (int)count;
                corners[count++] = batch.corners[*corner];
            }
            *corner = place[*corner];
        }
        batch.corners = corners;
        batch.corner_count = count;
        batch.faces = kept;
        PUSH(&out.batches, batch);
    }
    NEED(out.batches.count, "%s draws nothing without its arms", mesh->name);
    if (mesh->joint_count) {
        level_pose(&out.batches, world_of(mesh->parents, mesh->rest, mesh->joint_count), mesh->joint_count);
    }
    return out;
}

void weapon_box(const WeaponMesh *mesh, Vec *low, Vec *high)
{
    const Place *world = mesh->joint_count ? world_of(mesh->parents, mesh->rest, mesh->joint_count) : nullptr;
    *low = (Vec){{INFINITY, INFINITY, INFINITY}};
    *high = (Vec){{-INFINITY, -INFINITY, -INFINITY}};
    for (size_t i = 0; i < mesh->batches.count; i++) {
        for (size_t k = 0; k < mesh->batches.items[i].corner_count; k++) {
            const Corner *corner = &mesh->batches.items[i].corners[k];
            Vec at = corner->position;
            if (world) {
                at = vec_add(world[corner->joint].at, quat_rotate(world[corner->joint].turn, at));
            }
            for (int axis = 0; axis < 3; axis++) {
                low->v[axis] = fmin(low->v[axis], at.v[axis]);
                high->v[axis] = fmax(high->v[axis], at.v[axis]);
            }
        }
    }
}

void weapon_settle(WeaponMesh *still, Quat turn, double length, Vec grip)
{
    NEED(!still->joint_count, "%s is no still mesh", still->name);
    Vec low, high;
    for (size_t i = 0; i < still->batches.count; i++) {
        for (size_t k = 0; k < still->batches.items[i].corner_count; k++) {
            Corner *corner = &still->batches.items[i].corners[k];
            corner->position = quat_rotate(turn, corner->position);
            corner->normal = quat_rotate(turn, corner->normal);
        }
    }
    weapon_box(still, &low, &high);
    Vec size = vec_minus(high, low);
    double longest = fmax(size.v[0], fmax(size.v[1], size.v[2]));
    NEED(longest > 0 && length > 0, "%s has no size", still->name);
    Vec origin = low;
    for (int axis = 0; axis < 3; axis++) {
        origin.v[axis] += size.v[axis] * grip.v[axis];
    }
    for (size_t i = 0; i < still->batches.count; i++) {
        for (size_t k = 0; k < still->batches.items[i].corner_count; k++) {
            Corner *corner = &still->batches.items[i].corners[k];
            corner->position = vec_scaled(vec_minus(corner->position, origin), length / longest);
        }
    }
}

WeaponTip weapon_tip(const WeaponMesh *mesh, const WeaponArms *arms)
{
    enum { MOST = 256 };
    static const double SHARE = 0.03; /* of the length that counts as the tip */
    const Place *world = mesh->joint_count ? world_of(mesh->parents, mesh->rest, mesh->joint_count) : nullptr;
    double low = INFINITY, high = -INFINITY;
    WeaponTip out = {0};
    size_t found = 0, carried[MOST] = {0};
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < mesh->batches.count; i++) {
            for (size_t k = 0; !is_arm(arms, &mesh->batches.items[i]) && k < mesh->batches.items[i].corner_count; k++) {
                const Corner *corner = &mesh->batches.items[i].corners[k];
                if (is_dropped(arms, corner->joint)) {
                    continue;
                }
                Vec at = corner->position;
                if (world) {
                    at = vec_add(world[corner->joint].at, quat_rotate(world[corner->joint].turn, at));
                }
                if (!pass) {
                    low = fmin(low, at.v[2]);
                    high = fmax(high, at.v[2]);
                } else if (at.v[2] >= high - SHARE * (high - low)) {
                    out.at = vec_add(out.at, at);
                    carried[corner->joint < MOST ? corner->joint : 0]++;
                    found++;
                }
            }
        }
    }
    NEED(found, "%s has no tip", mesh->name);
    out.at = vec_scaled(out.at, 1 / (double)found);
    for (int i = 1; i < MOST; i++) {
        out.joint = carried[i] > carried[out.joint] ? i : out.joint;
    }
    return out;
}

WeaponMesh weapon_bolt(const char *name, const uint8_t colour[static 4])
{
    static const double corners[6][3] = {{0, 0, 0.5}, {0, 0, -0.5}, {0.12, 0, 0}, {-0.12, 0, 0}, {0, 0.12, 0}, {0, -0.12, 0}};
    static const int faces[8][3] = {{0, 2, 4}, {0, 4, 3}, {0, 3, 5}, {0, 5, 2}, {1, 4, 2}, {1, 3, 4}, {1, 5, 3}, {1, 2, 5}};
    Batch batch = {.skin = {.texture = NO_TEXTURE}, .corner_count = COUNT(corners), .corners = mem(COUNT(corners), sizeof(Corner))};
    memcpy(batch.colour, colour, sizeof batch.colour);
    for (size_t i = 0; i < COUNT(corners); i++) {
        Vec at = {{corners[i][0], corners[i][1], corners[i][2]}};
        batch.corners[i] = (Corner){.position = at, .normal = at};
    }
    for (size_t i = 0; i < COUNT(faces); i++) {
        PUSH(&batch.faces, (Face){{faces[i][0], faces[i][1], faces[i][2]}});
    }
    WeaponMesh out = {.name = name};
    PUSH(&out.batches, batch);
    return out;
}

/* The surfaces of a model under construction. */
typedef struct {
    const LevelPictures *pictures;
    Glb glb;
    Json *materials, *textures, *samplers, *images;
    const Batch **keys;
    size_t key_count;
} Model;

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

/* A solid part shows from both sides. The far side of a clear shell must not cover what stands in it. */
static bool shows_both(const Batch *batch) { return !batch->blend || batch->double_sided; }

static int64_t material_of(Model *model, const Batch *batch)
{
    for (size_t i = 0; i < model->key_count; i++) {
        const Batch *key = model->keys[i];
        if (same_skin(key->skin, batch->skin) && key->mirror == batch->mirror && key->blend == batch->blend &&
            shows_both(key) == shows_both(batch) && !memcmp(key->colour, batch->colour, 4)) {
            return (int64_t)i;
        }
    }
    model->keys[model->key_count++] = batch;
    const LevelPicture *picture = batch->skin.texture == NO_TEXTURE ? nullptr : level_picture(model->pictures, batch);
    Json *prim = json_list(), *env = json_list();
    for (int k = 0; k < 4; k++) {
        json_push(prim, json_int(batch->colour[k]));
        json_push(env, json_int(k == 3 ? 255 : 0));
    }
    Json *shade = JSON_NEW({"metallicFactor", json_int(0)}, {"roughnessFactor", json_int(1)});
    Json *extras = JSON_NEW({"prim", prim}, {"env", env});
    Json *material = JSON_NEW({"pbrMetallicRoughness", shade}, {"doubleSided", json_bool(shows_both(batch))},
                              {"extras", extras});
    if (batch->blend) {
        json_set(material, "alphaMode", json_text("BLEND"));
    }
    if (picture) {
        Json *sampler = JSON_NEW({"wrapS", json_int(batch->mirror ? 33648 : 10497)}, {"wrapT", json_int(10497)},
                                 {"magFilter", json_int(9729)});
        Json *image = JSON_NEW({"uri", json_text(picture->paths[0])});
        Json *entry = JSON_NEW({"source", json_int(place_in(model->images, image))},
                               {"sampler", json_int(place_in(model->samplers, sampler))});
        json_set(shade, "baseColorTexture", JSON_NEW({"index", json_int(place_in(model->textures, entry))}));
        json_set(extras, "variations", json_texts(picture->paths, picture->count));
        json_set(extras, "frame_ticks", json_int(picture->count > 1 ? picture->ticks : 0));
        if (picture->cutout) {
            json_set(material, "alphaMode", json_text("MASK"));
            json_set(material, "alphaCutoff", json_float(0.5));
        }
    } else {
        double colour[4];
        for (int k = 0; k < 4; k++) {
            colour[k] = rounded(batch->colour[k] / 255.0, 4);
        }
        json_set(shade, "baseColorFactor", json_floats(colour, 4));
    }
    json_push(model->materials, material);
    return (int64_t)model->key_count - 1;
}

static Json *primitive_of(Model *model, const WeaponMesh *mesh, const Place *bind, const Batch *batch)
{
    const LevelPicture *picture = batch->skin.texture == NO_TEXTURE ? nullptr : level_picture(model->pictures, batch);
    double width = picture ? (double)picture->width : 1, height = picture ? (double)picture->height : 1;
    Doubles positions = {0}, normals = {0}, uvs = {0}, joints = {0}, weights = {0}, indices = {0};
    for (size_t i = 0; i < batch->corner_count; i++) {
        const Corner *corner = &batch->corners[i];
        Vec at = corner->position, normal = corner->normal;
        double length = vec_length(normal);
        normal = length > 0 ? vec_scaled(normal, 1 / length) : (Vec){{0, 1, 0}};
        if (bind) {
            at = vec_add(bind[corner->joint].at, quat_rotate(bind[corner->joint].turn, at));
            normal = quat_rotate(bind[corner->joint].turn, normal);
        }
        for (int k = 0; k < 3; k++) {
            PUSH(&positions, at.v[k]);
            PUSH(&normals, normal.v[k]);
        }
        PUSH(&uvs, corner->uv[0] / width);
        PUSH(&uvs, corner->uv[1] / height);
        for (int k = 0; k < 4; k++) {
            PUSH(&joints, k ? 0 : corner->joint);
            PUSH(&weights, k ? 0 : 1);
        }
    }
    for (size_t i = 0; i < 3 * batch->faces.count; i++) {
        PUSH(&indices, batch->faces.items[i / 3].corner[i % 3]);
    }
    int64_t material = material_of(model, batch);
    Json *attributes = json_object_of(nullptr, 0);
    json_set(attributes, "POSITION", glb_add(&model->glb, &positions, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "NORMAL", glb_add(&model->glb, &normals, "VEC3", FORM_F32, GL_VERTICES));
    json_set(attributes, "TEXCOORD_0", glb_add(&model->glb, &uvs, "VEC2", FORM_F32, GL_VERTICES));
    if (mesh->joint_count) {
        json_set(attributes, "JOINTS_0", glb_add(&model->glb, &joints, "VEC4", FORM_U16, GL_VERTICES));
        json_set(attributes, "WEIGHTS_0", glb_add(&model->glb, &weights, "VEC4", FORM_F32, GL_VERTICES));
    }
    Json *faces = glb_add(&model->glb, &indices, "SCALAR", FORM_U16, GL_INDICES);
    Json *out = JSON_NEW({"attributes", attributes}, {"indices", faces}, {"material", json_int(material)});
    if (mesh->joint_count) { /* the game hangs a part of a skinned model on the joint named here */
        json_set(out, "extras", JSON_NEW({"bone", json_int(batch->corners[0].joint)}));
    }
    return out;
}

static Json *one_of(Json *value)
{
    Json *out = json_list();
    json_push(out, value);
    return out;
}

/* The nodes of the joints, whose numbers come first, and the roots among them. */
static void add_joints(const WeaponMesh *mesh, Json *nodes, Json *roots, Json *joints)
{
    for (size_t i = 0; i < mesh->joint_count; i++) {
        Json *node = JSON_NEW({"name", json_text(mesh->joints[i])}, {"translation", json_floats(mesh->rest[i].at.v, 3)},
                              {"rotation", json_floats(mesh->rest[i].turn.v, 4)});
        Json *children = json_list();
        for (size_t k = 0; k < mesh->joint_count; k++) {
            if (mesh->parents[k] == (int)i) {
                json_push(children, json_int((int64_t)k));
            }
        }
        if (children->count) {
            json_set(node, "children", children);
        }
        json_push(nodes, node);
        json_push(joints, json_int((int64_t)i));
        if (mesh->parents[i] < 0) {
            json_push(roots, json_int((int64_t)i));
        }
    }
}

Bytes weapon_model(const WeaponMesh *mesh, const LevelPictures *pictures)
{
    Model model = {.pictures = pictures, .glb = glb_new(), .materials = json_list(), .textures = json_list(),
                   .samplers = json_list(), .images = json_list(), .keys = mem(mesh->batches.count, sizeof(Batch *))};
    const Place *bind = mesh->joint_count ? world_of(mesh->parents, mesh->rest, mesh->joint_count) : nullptr;
    Json *nodes = json_list(), *roots = json_list(), *joints = json_list(), *primitives = json_list();
    for (size_t i = 0; i < mesh->batches.count; i++) {
        json_push(primitives, primitive_of(&model, mesh, bind, &mesh->batches.items[i]));
    }
    add_joints(mesh, nodes, roots, joints);
    json_push(roots, json_int((int64_t)nodes->count));
    Json *body = JSON_NEW({"name", json_text(mesh->name)}, {"mesh", json_int(0)});
    json_push(nodes, body);
    Json *drawn = JSON_NEW({"name", json_text(mesh->name)}, {"primitives", primitives});
    Json *document = JSON_NEW({"scene", json_int(0)}, {"scenes", one_of(JSON_NEW({"nodes", roots}))}, {"nodes", nodes},
                              {"meshes", one_of(drawn)}, {"materials", model.materials});
    if (mesh->joint_count) {
        Doubles matrices = inverse_binds(bind, mesh->joint_count);
        json_set(body, "skin", json_int(0));
        json_set(document, "skins",
                 one_of(JSON_NEW({"joints", joints},
                                 {"inverseBindMatrices", glb_add(&model.glb, &matrices, "MAT4", FORM_F32, GL_VERTICES)})));
    }
    if (model.images->count) {
        json_set(document, "images", model.images);
        json_set(document, "textures", model.textures);
        json_set(document, "samplers", model.samplers);
    }
    return glb_finish(&model.glb, document);
}

/* A picture under construction with the depth of what each pixel shows. */
typedef struct {
    uint8_t *rgba;
    double *depth;
    size_t side;
    double scale, middle[2];
} Canvas;

static double edge(const double a[static 2], const double b[static 2], double x, double y)
{
    return (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
}

static void draw_face(Canvas *canvas, const Batch *batch, const Picture *picture, const int *face)
{
    static const Vec light = {{-0.77, 0.5, 0.4}};
    double at[3][2], depth[3], shade[3];
    for (int i = 0; i < 3; i++) {
        const Corner *corner = &batch->corners[face[i]];
        /* +z runs to the right for a viewer who stands at the right side of the weapon and looks along +x */
        at[i][0] = (double)canvas->side / 2 + (corner->position.v[2] - canvas->middle[0]) * canvas->scale;
        at[i][1] = (double)canvas->side / 2 - (corner->position.v[1] - canvas->middle[1]) * canvas->scale;
        depth[i] = -corner->position.v[0];
        double length = vec_length(corner->normal);
        shade[i] = 0.5 + 0.6 * (length > 0 ? fmax(vec_dot(corner->normal, light) / length, 0) : 0);
    }
    double area = edge(at[0], at[1], at[2][0], at[2][1]), last = (double)canvas->side - 1;
    if (fabs(area) < 1e-9) {
        return;
    }
    int left = (int)fmax(fmin(at[0][0], fmin(at[1][0], at[2][0])), 0), right = (int)fmin(fmax(at[0][0], fmax(at[1][0], at[2][0])), last);
    int top = (int)fmax(fmin(at[0][1], fmin(at[1][1], at[2][1])), 0), foot = (int)fmin(fmax(at[0][1], fmax(at[1][1], at[2][1])), last);
    for (int y = top; y <= foot; y++) {
        for (int x = left; x <= right; x++) {
            double part[3] = {edge(at[1], at[2], x + 0.5, y + 0.5) / area, edge(at[2], at[0], x + 0.5, y + 0.5) / area, 0};
            part[2] = 1 - part[0] - part[1];
            size_t pixel = (size_t)y * canvas->side + (size_t)x;
            double near = part[0] * depth[0] + part[1] * depth[1] + part[2] * depth[2];
            if (fmin(part[0], fmin(part[1], part[2])) < -1e-6 || near <= canvas->depth[pixel]) {
                continue;
            }
            const uint8_t *texel = batch->colour;
            if (picture) {
                double uv[2] = {0, 0};
                for (int i = 0; i < 3; i++) {
                    uv[0] += part[i] * batch->corners[face[i]].uv[0] / (double)picture->width;
                    uv[1] += part[i] * batch->corners[face[i]].uv[1] / (double)picture->height;
                }
                double u = batch->mirror ? 1 - fabs(modulo(uv[0], 2) - 1) : modulo(uv[0], 1);
                size_t column = (size_t)(u * (double)picture->width), row = (size_t)(modulo(uv[1], 1) * (double)picture->height);
                column = column < picture->width ? column : picture->width - 1;
                row = row < picture->height ? row : picture->height - 1;
                texel = picture->rgba + 4 * (row * picture->width + column);
            }
            if (texel[3] < 128) {
                continue;
            }
            double lit = part[0] * shade[0] + part[1] * shade[1] + part[2] * shade[2];
            canvas->depth[pixel] = near;
            for (int k = 0; k < 3; k++) {
                canvas->rgba[4 * pixel + (size_t)k] = (uint8_t)fmin(texel[k] * lit, 255);
            }
            canvas->rgba[4 * pixel + 3] = 255;
        }
    }
}

Bytes weapon_picture(const WeaponMesh *still, const LevelPictures *pictures, size_t side)
{
    Vec low, high;
    weapon_box(still, &low, &high);
    double extent = fmax(high.v[2] - low.v[2], high.v[1] - low.v[1]);
    NEED(extent > 0 && !still->joint_count, "%s has no side to draw", still->name);
    Canvas canvas = {.rgba = mem(side * side, 4), .depth = mem(side * side, sizeof(double)), .side = side,
                     .scale = 0.94 * (double)side / extent, .middle = {(low.v[2] + high.v[2]) / 2, (low.v[1] + high.v[1]) / 2}};
    for (size_t i = 0; i < side * side; i++) {
        canvas.depth[i] = -INFINITY;
    }
    for (size_t i = 0; i < still->batches.count; i++) {
        const Batch *batch = &still->batches.items[i];
        const LevelPicture *held = batch->skin.texture == NO_TEXTURE ? nullptr : level_picture(pictures, batch);
        Picture picture = held ? png_read(pack_bytes(pictures->pack, held->paths[0])) : (Picture){0};
        for (size_t f = 0; f < batch->faces.count; f++) {
            draw_face(&canvas, batch, held ? &picture : nullptr, batch->faces.items[f].corner);
        }
    }
    return png_write(side, side, canvas.rgba);
}
