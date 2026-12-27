/* The ANP3 animation packages of the disc.
 *
 * A track turns one bone, named by its id, and may move it. A key holds the rotation as four 16 bit numbers over 4096, the time in
 * sixtieths of a second and, in the moving form, the place as three numbers over 1024. */
#include <math.h>

#include "core/number.h"
#include "games/gtasa/gtasa.h"

enum { TURNS = 3, MOVES = 4, TICKS = 60, HEAD = 36, NAME = 24 };

static int le16s(Bytes data, size_t at) { return (int16_t)le16(data, at); }

static BoneTrack read_track(Bytes data, size_t *at)
{
    uint32_t kind = le32(data, *at + NAME), count = le32(data, *at + NAME + 4);
    BoneTrack out = {.bone = (int)le32(data, *at + NAME + 8), .count = count};
    NEED((kind == TURNS || kind == MOVES) && count && count <= data.size / 10, "a track of the form %u has %u keys", kind, count);
    out.keys = mem(count, sizeof *out.keys);
    *at += HEAD;
    for (size_t i = 0; i < count; i++) {
        TrackKey *key = &out.keys[i];
        Quat turn;
        for (size_t k = 0; k < 4; k++) {
            turn.v[k] = le16s(data, *at + 2 * k) / 4096.0;
        }
        key->place.turn = quat_unit(turn);
        key->time = le16s(data, *at + 8);
        key->moves = kind == MOVES;
        *at += 10;
        for (size_t k = 0; key->moves && k < 3; k++, *at += 2) {
            key->place.at.v[k] = le16s(data, *at) / 1024.0;
        }
    }
    return out;
}

void animations_add(Animations *out, Bytes package)
{
    NEED(package.size > HEAD && !memcmp(package.data, "ANP3", 4), "the file is no ANP3 package");
    size_t count = le32(package, 32), at = HEAD, held = out->count;
    for (size_t i = 0; i < count; i++) {
        Bytes field = cut(package, at, at + NAME);
        Animation animation = {.name = text("%.*s", NAME, (const char *)field.data), .number = (int)i,
                               .count = le32(package, at + NAME)};
        at += HEAD;
        NEED(animation.count <= package.size / HEAD, "an animation has %zu tracks", animation.count);
        animation.tracks = mem(animation.count, sizeof *animation.tracks);
        for (size_t t = 0; t < animation.count; t++) {
            animation.tracks[t] = read_track(package, &at);
        }
        bool known = false;
        for (size_t k = 0; k < held; k++) {
            known = known || !strcmp(out->items[k].name, animation.name);
        }
        if (!known) {
            PUSH(out, animation);
        }
    }
}

const BoneTrack *animation_track(const Animation *animation, int bone)
{
    const BoneTrack *out = nullptr;
    for (size_t i = 0; i < animation->count; i++) {
        out = animation->tracks[i].bone == bone ? &animation->tracks[i] : out;
    }
    return out;
}

Place track_sample(const BoneTrack *track, double time, bool *moves)
{
    size_t after = 0;
    while (after < track->count && track->keys[after].time <= time) {
        after++;
    }
    const TrackKey *first = &track->keys[after ? after - 1 : 0];
    const TrackKey *second = &track->keys[after < track->count ? after : track->count - 1];
    double span = second->time - first->time, share = span > 0 ? fmin(fmax((time - first->time) / span, 0), 1) : 0;
    double same[4];
    Place out = first->place;
    for (int k = 0; k < 4; k++) {
        same[k] = first->place.turn.v[k] * second->place.turn.v[k];
    }
    double sign = total(same, 4) >= 0 ? 1 : -1;
    for (int k = 0; k < 4; k++) {
        out.turn.v[k] += (sign * second->place.turn.v[k] - first->place.turn.v[k]) * share;
    }
    for (int k = 0; first->moves && k < 3; k++) {
        out.at.v[k] += (second->place.at.v[k] - first->place.at.v[k]) * share;
    }
    out.turn = quat_unit(out.turn);
    *moves = first->moves;
    return out;
}

double frame_ticks(void) { return (double)TICKS / CLIP_RATE; }

size_t animation_frames(const Animation *animation)
{
    int end = 0;
    NEED(animation->count, "the animation %s has no tracks", animation->name);
    for (size_t i = 0; i < animation->count; i++) {
        const BoneTrack *track = &animation->tracks[i];
        end = track->keys[track->count - 1].time > end ? track->keys[track->count - 1].time : end;
    }
    return (size_t)(end * CLIP_RATE / TICKS) + 1;
}
