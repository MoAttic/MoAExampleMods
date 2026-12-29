#include "core/figure_read.h"

#include "core/files.h"

Poses figure_frames(Bytes body, const Json *row, size_t joints)
{
    size_t start = (size_t)json_get_int(row, "offset"), count = (size_t)json_get_int(row, "frames");
    Poses out = {0};
    for (size_t f = 0; f < count; f++) {
        Place *pose = mem(joints, sizeof *pose);
        for (size_t k = 0; k < 7 * joints; k++) {
            double value = le_float(body, start + 4 * (7 * joints * f + k));
            *(k % 7 < 3 ? &pose[k / 7].at.v[k % 7] : &pose[k / 7].turn.v[k % 7 - 3]) = value;
        }
        PUSH(&out, pose);
    }
    return out;
}

Bones figure_bones(const Json *rig, Bytes model)
{
    Bytes held;
    const Json *joints = json_get(rig, "joints"), *nodes = json_get(glb_parts(model, &held), "nodes");
    NEED(nodes->count > joints->count, "a model has %zu nodes for the %zu joints of its rig and a mesh", nodes->count, joints->count);
    const char **names = mem(joints->count, sizeof *names);
    int *parents = mem(joints->count, sizeof *parents);
    Place *rest = mem(joints->count, sizeof *rest);
    for (size_t i = 0; i < joints->count; i++) {
        names[i] = json_get_text(joints->items[i], "name");
        parents[i] = (int)json_get_int(joints->items[i], "parent");
        NEED(!strcmp(json_get_text(nodes->items[i], "name"), names[i]), "node %zu of a model is not the joint %s of its rig", i, names[i]);
        json_numbers(json_get(nodes->items[i], "translation"), rest[i].at.v, 3);
        json_numbers(json_get(nodes->items[i], "rotation"), rest[i].turn.v, 4);
    }
    return (Bones){names, parents, joints->count, rest};
}
