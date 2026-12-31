#include "core/pairing.h"

Pairing pairing_of(const PairingBody *bodies, size_t count)
{
    Pairing out = {count, 0};
    for (size_t i = 0; i < count; i++) {
        if (bodies[i].whole && (out.body == count || bodies[i].triangles > bodies[out.body].triangles)) {
            out.body = i;
        }
        if (bodies[i].moves > bodies[out.clips].moves) {
            out.clips = i;
        }
    }
    NEED(out.body < count, "none of %zu bodies is whole", count);
    NEED(bodies[out.clips].moves, "none of %zu bodies brings a move", count);
    return out;
}

size_t pairing_triangles(const Batches *batches)
{
    size_t out = 0;
    for (size_t i = 0; i < batches->count; i++) {
        out += batches->items[i].faces.count;
    }
    return out;
}

/* Whether a corner hangs on one of three joints. A NULL and a joint that the figure lacks carry nothing. */
static bool carries(const Batches *batches, const char *const *joints, size_t count, const char *const names[3])
{
    for (size_t i = 0; i < batches->count; i++) {
        const Batch *batch = &batches->items[i];
        for (size_t k = 0; k < batch->corner_count; k++) {
            const int joint = batch->corners[k].joint;
            NEED(joint >= 0 && (size_t)joint < count, "a vertex follows the joint %d of %zu", joint, count);
            for (size_t n = 0; n < 3; n++) {
                if (names[n] && !strcmp(joints[joint], names[n])) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool pairing_whole(const Batches *batches, const char *const *joints, size_t count)
{
    static const char *const parts[][3] = {{"head"},
                                           {"pelvis", "spine", "chest"},
                                           {"upper_arm_r", "forearm_r", "hand_r"},
                                           {"upper_arm_l", "forearm_l", "hand_l"},
                                           {"thigh_r", "shin_r", "foot_r"},
                                           {"thigh_l", "shin_l", "foot_l"}};
    bool out = true;
    for (size_t i = 0; i < COUNT(parts); i++) {
        out = out && carries(batches, joints, count, parts[i]);
    }
    return out;
}

static PairingBody measured(const Figure *figure, const Batches *batches, size_t moves)
{
    return (PairingBody){pairing_triangles(batches), moves, pairing_whole(batches, figure->joints, figure->joint_count)};
}

void pairing_wear(Figure *figure, const Costume *looks, size_t count)
{
    NEED(!figure->costume_count, "%s has further looks before its bodies are compared", figure->id);
    PairingBody *bodies = mem(count + 1, sizeof *bodies);
    bodies[0] = measured(figure, &figure->batches, figure->clip_count);
    for (size_t i = 0; i < count; i++) {
        bodies[i + 1] = measured(figure, &looks[i].batches, looks[i].moves);
    }
    const Pairing best = pairing_of(bodies, count + 1);
    NEED(!best.clips, "%s: the look %s brings %zu moves of its own and the figure plays %zu", figure->id, looks[best.clips - 1].id,
         bodies[best.clips].moves, bodies[0].moves);
    Costume *further = mem(count + 1, sizeof *further);
    size_t kept = 0;
    for (size_t i = 0; i < count; i++) {
        if (i + 1 != best.body) {
            further[kept++] = looks[i];
        }
    }
    if (best.body) {
        const Costume *worn = &looks[best.body - 1];
        further[kept++] = (Costume){.id = "classic", .title = "Classic", .batches = figure->batches, .textures = figure->textures,
                                    .texture_count = figure->texture_count, .moves = figure->clip_count};
        figure->batches = worn->batches;
        figure->textures = worn->textures;
        figure->texture_count = worn->texture_count;
    }
    figure->costumes = further;
    figure->costume_count = kept;
}
