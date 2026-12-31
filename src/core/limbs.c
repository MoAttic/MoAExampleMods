#include "core/limbs.h"

#include <math.h>

static const double STILL = 0.01; /* units of the source that a joint at rest may move */
static const double UNEVEN = 0.1; /* the part by which the bones of the two arms may differ */
/* The part of its length that a bone may gain or lose in a clip. The third game itself slides a wrist by 0.08 as a fighter falls. The
 * bones of another body are off by 0.4. */
static const double STRETCH = 0.1;

void limbs_keep_bones(const char *clip, Poses *frames, const Place *bones, const int *parents, size_t joints)
{
    for (size_t j = 0; j < joints; j++) {
        if (parents[j] < 0) {
            continue;
        }
        const Vec first = frames->items[0][j].at;
        for (size_t f = 0; f < frames->count; f++) {
            NEED(vec_apart(frames->items[f][j].at, first) < STILL, "the clip %s moves the joint %zu along its parent", clip, j);
        }
        for (size_t f = 0; f < frames->count; f++) {
            frames->items[f][j].at = bones[j].at;
        }
    }
}

static const Place *idle_of(const Figure *figure)
{
    for (size_t i = 0; i < figure->clip_count; i++) {
        if (!strcmp(figure->clips[i].name, "idle_breath") && figure->clips[i].frames.count) {
            return figure->clips[i].frames.items[0];
        }
    }
    fail("%s has no idle clip to measure its arms in", figure->id);
}

void limbs_check_arms(const Figure *figure)
{
    /* the joints at the far ends of the upper arm and of the forearm */
    static const char *const ends[] = {"forearm", "hand"};
    const Place *idle = idle_of(figure);
    for (size_t e = 0; e < COUNT(ends); e++) {
        double lengths[2];
        size_t counted = 0;
        for (const char *side = "lr"; *side; side++) {
            const char *name = text("%s_%c", ends[e], *side);
            int joint = joint_index(figure->joints, figure->joint_count, name);
            if (figure->stray && !strcmp(figure->stray, name)) {
                continue;
            }
            double length = vec_length(idle[joint].at);
            NEED(length > 0, "%s: the bone that ends at %s has no length", figure->id, name);
            lengths[counted++] = length;
            for (size_t i = 0; i < figure->clip_count; i++) {
                const FigureClip *clip = &figure->clips[i];
                for (size_t f = 0; f < clip->frames.count; f++) {
                    double part = vec_length(clip->frames.items[f][joint].at) / length;
                    NEED(fabs(part - 1) <= STRETCH, "%s: the bone that ends at %s has %.3f of its length in %s", figure->id, name, part,
                         clip->name);
                }
            }
        }
        NEED(counted < 2 || fabs(lengths[0] - lengths[1]) <= UNEVEN * fmax(lengths[0], lengths[1]),
             "%s: the bone that ends at %s_l is %.3f long and that of the right side %.3f", figure->id, ends[e], lengths[0], lengths[1]);
    }
}

void limbs_stand_in_place(Poses *frames, const Place *idle, int joint, bool level)
{
    const Vec stand = idle[joint].at, first = frames->items[0][joint].at, last = frames->items[frames->count - 1][joint].at;
    for (size_t i = 0; i < frames->count; i++) {
        double part = frames->count > 1 ? (double)i / (double)(frames->count - 1) : 0;
        double *at = frames->items[i][joint].at.v;
        for (int k = 0; k < 2; k++) {
            at[k] -= first.v[k] - stand.v[k] + (last.v[k] - first.v[k]) * part;
        }
        at[2] -= level ? first.v[2] - stand.v[2] : 0;
    }
}
