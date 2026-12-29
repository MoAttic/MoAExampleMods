#include "core/gib_skin.h"

#include <math.h>

#include "core/files.h"

const double GIB_WELD = 1e-5;

/* The joints of the rig with the place where each one stands. */
static const Place *read_joints(GibSkin *out, const Json *joints)
{
    out->joint_count = joints->count;
    out->joints = mem(joints->count, sizeof *out->joints);
    out->parents = mem(joints->count, sizeof *out->parents);
    out->stands = mem(joints->count, sizeof *out->stands);
    Place *local = mem(joints->count, sizeof *local);
    for (size_t i = 0; i < joints->count; i++) {
        const Json *joint = joints->items[i];
        out->joints[i] = json_get_text(joint, "name");
        out->parents[i] = (int)json_get_int(joint, "parent");
        json_numbers(json_get(joint, "position"), local[i].at.v, 3);
        json_numbers(json_get(joint, "rotation"), local[i].turn.v, 4);
    }
    const Place *world = world_of(out->parents, local, joints->count);
    for (size_t i = 0; i < joints->count; i++) {
        out->stands[i] = world[i].at;
    }
    return world;
}

static Vec moved(const double *matrix, const double *at)
{
    Vec out;
    for (int axis = 0; axis < 3; axis++) {
        out.v[axis] = matrix[axis] * at[0] + matrix[4 + axis] * at[1] + matrix[8 + axis] * at[2] + matrix[12 + axis];
    }
    return out;
}

static bool same_place(Vec a, Vec b, double apart)
{
    return fabs(a.v[0] - b.v[0]) <= apart && fabs(a.v[1] - b.v[1]) <= apart && fabs(a.v[2] - b.v[2]) <= apart;
}

static void weld(GibSkin *skin, double apart, bool across)
{
    for (size_t i = 0; i < skin->count; i++) {
        size_t first = 0;
        while (first < i && (skin->same[first] != (int)first || (!across && skin->bones[first] != skin->bones[i]) ||
                             !same_place(skin->places[first], skin->places[i], apart))) {
            first++;
        }
        skin->same[i] = (int)first;
    }
}

void gib_skin_weld(GibSkin *skin, double apart) { weld(skin, apart, true); }

GibSkin gib_skin_read(const Pack *pack, const char *fighter)
{
    GibSkin out = {0};
    const char *path = text("models/%s/%s.glb", pack->id, fighter);
    const Place *world = read_joints(&out, json_get(pack_json(pack, text("data/%s/%s/rig.json", pack->id, fighter)), "joints"));
    Bytes blob;
    const Json *model = glb_parts(pack_bytes(pack, path), &blob), *skins = json_get(model, "skins"), *meshes = json_get(model, "meshes");
    NEED(skins->count == 1 && meshes->count == 1, "%s: a fighter has one mesh and one skin", path);
    Doubles binds = glb_numbers(model, blob, json_get_int(skins->items[0], "inverseBindMatrices"), nullptr);
    NEED(binds.count == 16 * out.joint_count, "%s: the skin has other joints than the rig", path);
    const Json *primitives = json_get(meshes->items[0], "primitives");
    Doubles places = {0}, bones = {0}, corners = {0};
    for (size_t p = 0; p < primitives->count; p++) {
        const Json *attributes = json_get(primitives->items[p], "attributes");
        Doubles at = glb_numbers(model, blob, json_get_int(attributes, "POSITION"), nullptr);
        Doubles joints = glb_numbers(model, blob, json_get_int(attributes, "JOINTS_0"), nullptr);
        Doubles faces = glb_numbers(model, blob, json_get_int(primitives->items[p], "indices"), nullptr);
        double base = (double)(places.count / 3);
        NEED(at.count % 3 == 0 && joints.count / 4 == at.count / 3, "%s: a vertex has no place or no joint", path);
        for (size_t i = 0; i < at.count; i++) {
            PUSH(&places, at.items[i]);
        }
        for (size_t i = 0; i < joints.count; i += 4) {
            NEED(joints.items[i] < (double)out.joint_count, "%s: a vertex follows no joint of the rig", path);
            PUSH(&bones, joints.items[i]);
        }
        for (size_t i = 0; i < faces.count / 3 * 3; i++) { /* the words after the last face are padding */
            NEED(faces.items[i] < (double)(at.count / 3), "%s: a face names no vertex", path);
            PUSH(&corners, base + faces.items[i]);
        }
    }
    out.count = bones.count;
    out.places = mem(out.count, sizeof *out.places);
    out.bones = mem(out.count, sizeof *out.bones);
    out.same = mem(out.count, sizeof *out.same);
    out.faces = mem(corners.count / 3, sizeof *out.faces);
    for (size_t i = 0; i < out.count; i++) {
        int bone = out.bones[i] = (int)bones.items[i];
        out.places[i] = vec_add(world[bone].at, quat_rotate(world[bone].turn, moved(binds.items + 16 * bone, places.items + 3 * i)));
    }
    weld(&out, 0, false);
    for (size_t i = 0; i + 2 < corners.count; i += 3) {
        Face face = {{(int)corners.items[i], (int)corners.items[i + 1], (int)corners.items[i + 2]}};
        int a = out.same[face.corner[0]], b = out.same[face.corner[1]], c = out.same[face.corner[2]];
        if (a != b && b != c && a != c) {
            out.faces[out.face_count++] = face;
        }
    }
    NEED(out.face_count, "%s: the fighter has no skin", path);
    return out;
}

bool gib_within(const GibRegion *region, Vec at)
{
    bool out = true;
    for (int axis = 0; axis < 3; axis++) {
        out = out && at.v[axis] >= region->low.v[axis] && at.v[axis] <= region->high.v[axis];
    }
    return out;
}

GibSearch gib_search_new(const GibSkin *skin)
{
    return (GibSearch){mem(skin->count, sizeof(int)), mem(skin->count, sizeof(bool)), mem(skin->count, sizeof(bool)),
                       mem(skin->count, sizeof(bool))};
}

static int root_of(int *roots, int vertex)
{
    while (roots[vertex] != vertex) {
        vertex = roots[vertex] = roots[roots[vertex]];
    }
    return vertex;
}

void gib_search(GibSearch *search, const GibSkin *skin, const GibRegion *region, const int *owners, int part)
{
    for (size_t i = 0; i < skin->count; i++) {
        search->roots[i] = (int)i;
        search->seeds[i] = false;
        search->reached[i] = gib_beyond(region, skin->places[i]) > 0 && gib_within(region, skin->places[i]);
    }
    for (size_t f = 0; f < skin->face_count; f++) {
        for (int k = 0; k < 3; k++) {
            int a = skin->same[skin->faces[f].corner[k]], b = skin->same[skin->faces[f].corner[(k + 1) % 3]];
            if (search->reached[a] && search->reached[b]) {
                search->roots[root_of(search->roots, a)] = root_of(search->roots, b);
            }
        }
    }
    for (size_t f = 0; f < skin->face_count; f++) {
        for (int k = 0; k < 3; k++) {
            int vertex = skin->faces[f].corner[k];
            if (owners[skin->bones[vertex]] == part && search->reached[vertex]) {
                search->seeds[root_of(search->roots, skin->same[vertex])] = true;
            }
        }
    }
    for (size_t i = 0; i < skin->count; i++) {
        search->part[i] = search->reached[i] && search->seeds[root_of(search->roots, skin->same[i])];
    }
}
