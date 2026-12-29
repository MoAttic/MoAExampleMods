#include "core/clip_patch.h"

#include <math.h>

#include "core/catalog.h"
#include "core/files.h"
#include "core/hold.h"
#include "core/number.h"
#include "core/schema.h"
#include "core/skin.h"

static const double MUZZLE = 0.35; /* metres ahead of the hand */
static const char *const STEPS[] = {"run", "run_back", "strafe_left", "strafe_right"};

typedef struct {
    const char *name;
    Json *row; /* its line in clips.json */
    Poses frames;
} Clip;

typedef struct {
    Clip *items;
    size_t count, room;
} Clips;

static Clip *clip_find(const Clips *clips, const char *name)
{
    for (size_t i = 0; i < clips->count; i++) {
        if (!strcmp(clips->items[i].name, name)) {
            return &clips->items[i];
        }
    }
    return nullptr;
}

/* The weighted sum of whole poses. Each rotation goes the short way round from that of the first pose. */
static Place *blend(const Place *const *poses, const double *weights, size_t count, size_t joints)
{
    Place *out = mem(joints, sizeof *out);
    for (size_t j = 0; j < joints; j++) {
        double parts[4], turned[4];
        for (int k = 0; k < 3; k++) {
            for (size_t i = 0; i < count; i++) {
                parts[i] = weights[i] * poses[i][j].at.v[k];
            }
            out[j].at.v[k] = total(parts, count);
        }
        double signs[4];
        for (size_t i = 0; i < count; i++) {
            for (int k = 0; k < 4; k++) {
                parts[k] = poses[0][j].turn.v[k] * poses[i][j].turn.v[k];
            }
            signs[i] = total(parts, 4) >= 0 ? weights[i] : -weights[i];
        }
        for (int k = 0; k < 4; k++) {
            for (size_t i = 0; i < count; i++) {
                parts[i] = signs[i] * poses[i][j].turn.v[k];
            }
            turned[k] = total(parts, count);
        }
        double length = length_of(turned, 4);
        for (int k = 0; k < 4; k++) {
            out[j].turn.v[k] = turned[k] / length;
        }
    }
    return out;
}

/* The pose at a time in frames, on the Catmull-Rom curve through all poses. */
static Place *between(const Poses *poses, double at, bool loop, size_t joints)
{
    long index = (long)floor(at), last = (long)poses->count - 1;
    double part = at - (double)index;
    if (part < 1e-9) {
        return poses->items[index];
    }
    /* the pose that the time follows first, the one before, the next and the one after that */
    const long around[] = {index, index - 1, index + 1, index + 2};
    const Place *picked[4];
    for (int i = 0; i < 4; i++) {
        long place = around[i] < 0 ? 0 : around[i] > last ? last : around[i];
        picked[i] = poses->items[loop ? (around[i] + last + 1) % (last + 1) : place];
    }
    double square = part * part, cube = part * part * part;
    double weights[] = {1 - 2.5 * square + 1.5 * cube, (-part + 2 * square - cube) / 2, (part + 4 * square - 3 * cube) / 2,
                        (cube - square) / 2};
    return blend(picked, weights, 4, joints);
}

/* The frames of a clip after its trim, its speed and its close. */
static Poses timed(const Clip *clip, const Json *spec, size_t joints)
{
    const Json *trim = json_get(spec, "trim");
    size_t first = (size_t)trim->items[0]->whole, last = (size_t)trim->items[1]->whole, close = (size_t)json_get_int(spec, "close");
    double speed = json_get_number(spec, "speed");
    bool loop = clip_loops(clip->name), round_trip = loop && !close; /* the curve itself leads from the last pose to the first */
    NEED(first <= last && last < clip->frames.count, "%s: a trim of %zu to %zu does not lie in its %zu frames", clip->name, first,
         last, clip->frames.count);
    Poses kept = {.items = clip->frames.items + first, .count = last - first + 1}, out = {0};
    size_t span = round_trip ? kept.count : kept.count - 1, steps = (size_t)whole((double)span / speed);
    NEED(!span || steps, "%s: at speed %g no frame of it is left", clip->name, speed);
    for (size_t i = 0; i < (round_trip ? steps : steps + 1); i++) {
        PUSH(&out, between(&kept, steps ? (double)(i * span) / (double)steps : 0, round_trip, joints));
    }
    /* The first frame of a loop follows its last, so the way back stops one short of it. */
    for (size_t i = 1; i <= close; i++) {
        double part = (double)i / (double)(loop ? close + 1 : close), ease = part * part * (3 - 2 * part);
        PUSH(&out, blend((const Place *[]){kept.items[kept.count - 1], kept.items[0]}, (double[]){1 - ease, ease}, 2, joints));
    }
    return out;
}

/* The turn of a joint at a frame, linear between its keys. */
static Quat key_turn(const Json *keys, double frame)
{
    double degrees[3], low[4], high[4];
    json_numbers(keys->items[0], high, 4);
    memcpy(degrees, high + 1, sizeof degrees);
    for (size_t i = 1; i < keys->count && frame > high[0]; i++) {
        memcpy(low, high, sizeof low);
        json_numbers(keys->items[i], high, 4);
        double part = (frame - low[0]) / (high[0] - low[0]);
        for (int k = 0; k < 3; k++) {
            degrees[k] = frame <= high[0] ? low[k + 1] + (high[k + 1] - low[k + 1]) * part : high[k + 1];
        }
    }
    Quat out = NO_TURN;
    for (int axis = 0; axis < 3; axis++) {
        double half = degrees[axis] * (M_PI / 180) / 2;
        Quat step = {{0, 0, 0, cos(half)}};
        step.v[axis] = sin(half);
        out = quat_multiply(step, out);
    }
    return out;
}

static double lowest(const Bones *bones, const Place *world, const Json *plant)
{
    double out = INFINITY;
    for (size_t i = 0; i < plant->count; i++) {
        out = fmin(out, world[joint_index(bones->names, bones->count, plant->items[i]->text)].at.v[1]);
    }
    return out;
}

/* What an authored clip or an adjust adds to frames. */
typedef struct {
    const char *name;
    size_t frames;
    const Json *joints, *plant; /* plant may be NULL */
    bool backward, still;
} Motion;

static Poses patched(const Bones *bones, const Poses *base, const Motion *motion)
{
    const Json *joints = motion->joints;
    for (size_t i = 0; i < joints->count; i++) {
        const Json *keys = joints->items[i];
        (void)joint_index(bones->names, bones->count, joints->keys[i]);
        for (size_t k = 0; k < keys->count; k++) {
            double at = json_number(keys->items[k]->items[0]);
            NEED(at < (double)motion->frames && (!k || at > json_number(keys->items[k - 1]->items[0])),
                 "%s: keys must go forward and stay inside the clip", motion->name);
        }
    }
    Poses out = {0};
    for (size_t frame = 0; frame < motion->frames; frame++) {
        size_t place = motion->still ? 0 : frame % base->count;
        Place *pose = mem(bones->count, sizeof *pose);
        memcpy(pose, base->items[motion->backward ? base->count - 1 - place : place], bones->count * sizeof *pose);
        const Place *before = world_of(bones->parents, pose, bones->count);
        for (size_t i = 0; i < joints->count; i++) {
            int joint = joint_index(bones->names, bones->count, joints->keys[i]), parent = bones->parents[joint];
            const Place *now = world_of(bones->parents, pose, bones->count);
            Quat above = parent >= 0 ? now[parent].turn : NO_TURN;
            Quat turned = quat_multiply(key_turn(joints->items[i], (double)frame), now[joint].turn);
            pose[joint].turn = quat_multiply(quat_inverse(above), turned);
        }
        if (motion->plant && motion->plant->count) {
            const Place *after = world_of(bones->parents, pose, bones->count);
            double drop = lowest(bones, before, motion->plant) - lowest(bones, after, motion->plant);
            for (size_t j = 0; j < bones->count; j++) {
                pose[j].at.v[1] += bones->parents[j] < 0 ? drop : 0;
            }
        }
        PUSH(&out, pose);
    }
    return out;
}

/* A loop that starts where the left foot is highest over the right one, read from the first harmonic of the two heights, so no
 * single frame decides. A figure without two feet has no stride. */
static Poses in_stride(const Bones *bones, const Poses *frames)
{
    int left = text_index(bones->names, bones->count, "foot_l"), right = text_index(bones->names, bones->count, "foot_r");
    if (left < 0 || right < 0) {
        return *frames;
    }
    double *sines = mem(frames->count, sizeof *sines), *cosines = mem(frames->count, sizeof *cosines);
    double count = (double)frames->count;
    for (size_t i = 0; i < frames->count; i++) {
        const Place *now = world_of(bones->parents, frames->items[i], bones->count);
        double apart = now[left].at.v[1] - now[right].at.v[1], turn = 2 * M_PI * (double)i / count;
        sines[i] = apart * sin(turn);
        cosines[i] = apart * cos(turn);
    }
    double ahead = atan2(total(sines, frames->count), total(cosines, frames->count));
    long first = whole(ahead / (2 * M_PI) * count) % (long)frames->count;
    first += first < 0 ? (long)frames->count : 0;
    Poses out = {0};
    for (size_t i = 0; i < frames->count; i++) {
        PUSH(&out, frames->items[((size_t)first + i) % frames->count]);
    }
    return out;
}

static Poses read_frames(Bytes body, const Json *row, size_t joints)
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

static void put_frames(Buffer *out, const Poses *frames, size_t joints)
{
    for (size_t i = 0; i < frames->count * joints; i++) {
        const Place *place = &frames->items[i / joints][i % joints];
        for (int k = 0; k < 7; k++) {
            put_f32(out, k < 3 ? place->at.v[k] : place->turn.v[k - 3]);
        }
    }
}

/* The clip with the weapon in both hands, unless the hold keeps it as it is. The numbers are rounded as the file stores them, so
 * the bind and the authored clips start from the pose the game reads. */
static Poses armed(const Hold *hold, const Json *keep, const Bones *bones, const char *name, const Poses *frames)
{
    bool kept = false;
    for (size_t i = 0; i < keep->count; i++) {
        kept = kept || !strcmp(keep->items[i]->text, name);
    }
    Poses out = {0};
    for (size_t i = 0; i < frames->count; i++) {
        Place *pose = kept ? mem(bones->count, sizeof *pose) : hold_pose(hold, bones, frames->items[i]);
        if (kept) {
            memcpy(pose, frames->items[i], bones->count * sizeof *pose);
        }
        for (size_t k = 0; k < 7 * bones->count; k++) {
            double *value = k % 7 < 3 ? &pose[k / 7].at.v[k % 7] : &pose[k / 7].turn.v[k % 7 - 3];
            *value = (double)(float)*value;
        }
        PUSH(&out, pose);
    }
    return out;
}

/* Gives every tag the axes of the model in the bind pose, and puts the weapon tags in the right palm, so a weapon placed by them
 * points forward. */
static void aim_tags(const Json *rig, const Bones *bones, const Place *bind, Vec palm)
{
    const Json *tags = json_get(rig, "tags");
    for (size_t i = 0; i < tags->count; i++) {
        Json *tag = tags->items[i];
        const char *name = json_get_text(tag, "tag");
        Quat back = quat_inverse(bind[joint_index(bones->names, bones->count, json_get_text(tag, "joint"))].turn);
        json_set(tag, "rotation", json_floats(back.v, 4));
        bool muzzle = !strcmp(name, "tag_muzzle");
        if (muzzle || !strcmp(name, "tag_weapon")) {
            Vec at = muzzle ? vec_add(palm, quat_rotate(back, (Vec){{0, 0, MUZZLE}})) : palm;
            json_set(tag, "position", json_floats(at.v, 3));
        }
    }
}

static void store(Buffer *blob, size_t start, const Doubles *values)
{
    Buffer part = {0};
    for (size_t i = 0; i < values->count; i++) {
        put_f32(&part, values->items[i]);
    }
    NEED(start + part.size <= blob->size, "a model file is cut short");
    memcpy(blob->data + start, part.data, part.size);
}

static Vec vec_in(const Doubles *values, size_t i)
{
    return (Vec){{values->items[3 * i], values->items[3 * i + 1], values->items[3 * i + 2]}};
}

/* The model bound to a new pose in place of an old one. */
static Bytes moved_model(Bytes data, const Bones *bones, const Place *old, const Place *new, const Place *pose)
{
    Bytes held;
    Json *document = glb_parts(data, &held);
    Buffer blob = {0};
    put_bytes(&blob, held);
    const Json *meshes = json_get(document, "meshes"), *accessors = json_get(document, "accessors");
    for (size_t m = 0; m < meshes->count; m++) {
        const Json *primitives = json_get(meshes->items[m], "primitives");
        for (size_t p = 0; p < primitives->count; p++) {
            const Json *attributes = json_get(primitives->items[p], "attributes");
            size_t at_positions, at_normals;
            Doubles joints = glb_numbers(document, held, json_get_int(attributes, "JOINTS_0"), nullptr);
            Doubles positions = glb_numbers(document, held, json_get_int(attributes, "POSITION"), &at_positions);
            Doubles normals = glb_numbers(document, held, json_get_int(attributes, "NORMAL"), &at_normals);
            double low[3], high[3];
            for (size_t i = 0; i < positions.count / 3; i++) {
                size_t joint = (size_t)joints.items[4 * i];
                Quat turn = quat_multiply(new[joint].turn, quat_inverse(old[joint].turn));
                Vec point = vec_add(new[joint].at, quat_rotate(turn, vec_minus(vec_in(&positions, i), old[joint].at)));
                Vec normal = quat_rotate(turn, vec_in(&normals, i));
                for (int k = 0; k < 3; k++) {
                    double value = (double)(float)point.v[k];
                    low[k] = !i || value < low[k] ? value : low[k];
                    high[k] = !i || value > high[k] ? value : high[k];
                }
                memcpy(positions.items + 3 * i, point.v, sizeof point.v);
                memcpy(normals.items + 3 * i, normal.v, sizeof normal.v);
            }
            store(&blob, at_positions, &positions);
            store(&blob, at_normals, &normals);
            Json *accessor = accessors->items[json_get_int(attributes, "POSITION")];
            json_set(accessor, "min", json_floats(low, 3));
            json_set(accessor, "max", json_floats(high, 3));
        }
    }
    size_t at_binds;
    (void)glb_numbers(document, held, json_get_int(json_get(document, "skins")->items[0], "inverseBindMatrices"), &at_binds);
    Doubles matrices = inverse_binds(new, bones->count);
    store(&blob, at_binds, &matrices);
    const Json *nodes = json_get(document, "nodes");
    for (size_t i = 0; i < bones->count; i++) { /* the mesh node follows the joints */
        json_set(nodes->items[i], "translation", json_floats(pose[i].at.v, 3));
        json_set(nodes->items[i], "rotation", json_floats(pose[i].turn.v, 4));
    }
    return glb_file(document, bytes_of(&blob));
}

/* The joints with the pose that the model is bound in. The rig does not hold that pose: it holds how the figure stands straight. */
static Bones read_bones(const Json *rig, Bytes model)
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

static bool flag(const Json *object, const char *key)
{
    const Json *found = json_find(object, key);
    return found && found->truth;
}

/* The clips that an overlay adjusts, with their added motion. It goes into the source frames before the hold, so the hold keeps
 * the weapon level through it. They are written last, so an authored clip that repeats the frames of one does not carry the
 * motion. */
static Clips adjusted(const Json *spec, const Bones *bones, const Clips *clips, const char *file)
{
    const Json *changes = json_get(spec, "adjust");
    Clips out = {0};
    for (size_t i = 0; i < changes->count; i++) {
        const char *name = json_get_text(changes->items[i], "clip");
        const Clip *clip = clip_find(clips, name);
        NEED(clip, "%s: the figure lacks the clip %s to adjust", file, name);
        Motion motion = {.name = name, .frames = clip->frames.count, .joints = json_get(changes->items[i], "joints")};
        PUSH(&out, (Clip){name, nullptr, patched(bones, &clip->frames, &motion)});
    }
    return out;
}

static void retime(const Json *spec, const Bones *bones, Clips *clips, const char *file)
{
    const Json *changes = json_get(spec, "timing");
    for (size_t i = 0; i < changes->count; i++) {
        const char *name = json_get_text(changes->items[i], "clip");
        Clip *clip = clip_find(clips, name);
        for (size_t k = 0; k < i; k++) {
            NEED(strcmp(json_get_text(changes->items[k], "clip"), name), "%s: timing names %s twice", file, name);
        }
        NEED(clip, "%s: timing names %s, which the figure lacks", file, name);
        clip->frames = timed(clip, changes->items[i], bones->count);
    }
}

static void author(const Json *spec, const Bones *bones, Clips *clips, const char *file)
{
    const Json *made = json_get(spec, "clips");
    for (size_t i = 0; i < made->count; i++) {
        const Json *clip = made->items[i];
        const char *name = json_get_text(clip, "name"), *over = json_get_text(clip, "over");
        const Clip *base = clip_find(clips, over);
        NEED(!clip_find(clips, name) && base, "%s: %s is a clip the figure has, or %s is one it lacks", file, name, over);
        Motion motion = {name, (size_t)json_get_int(clip, "frames"), json_get(clip, "joints"), json_get(clip, "plant"),
                         flag(clip, "backward"), flag(clip, "still")};
        Json *row = JSON_NEW({"name", json_text(name)}, {"source_clip", json_get(base->row, "source_clip")},
                             {"rate", json_int(CLIP_RATE)}, {"loop", json_bool(clip_loops(name))});
        PUSH(clips, (Clip){name, row, patched(bones, &base->frames, &motion)});
    }
}

static Clips read_clips(const Json *listing, Bytes body, size_t joints)
{
    const Json *rows = json_get(listing, "clips");
    Clips out = {0};
    for (size_t i = 0; i < rows->count; i++) {
        PUSH(&out, (Clip){json_get_text(rows->items[i], "name"), rows->items[i], read_frames(body, rows->items[i], joints)});
    }
    return out;
}

/* Writes the clips and their list. */
static Bytes write_clips(Json *listing, Bytes body, const Clips *clips, size_t joints)
{
    Buffer out = {0};
    Json *rows = json_list();
    put_bytes(&out, cut(body, 0, 12));
    put_le32(&out, (uint32_t)clips->count);
    for (size_t i = 0; i < clips->count; i++) {
        Json *row = json_copy(clips->items[i].row);
        json_set(row, "frames", json_int((int64_t)clips->items[i].frames.count));
        json_set(row, "offset", json_int((int64_t)out.size));
        json_push(rows, row);
        put_frames(&out, &clips->items[i].frames, joints);
    }
    json_set(listing, "clips", rows);
    return bytes_of(&out);
}

static void rewrite(Pack *pack, const Overlay *overlay, const char *path, Bytes data)
{
    PackFile *file = pack_find(pack, path);
    file->data = data;
    json_push(file->sources, overlay->row);
}

void clip_patch_apply(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file), *hold_spec = json_get(spec, "hold");
    schema_check(spec, schema_load("modinstaller.clip-patch/1"), overlay->file);
    NEED(pack_find(pack, overlay->to) && !strcmp(overlay->base, overlay->to),
         "%s: a clip patch names the clips.bin it was made for", overlay->file);
    const char *base = text("%.*s", (int)(strrchr(overlay->to, '/') - overlay->to), overlay->to);
    const char *fighter = strrchr(base, '/') + 1;
    const char *model = text("models/%s.glb", strchr(base, '/') + 1);
    const char *rig_path = text("%s/rig.json", base), *list_path = text("%s/clips.json", base);
    Json *rig = pack_json(pack, rig_path), *listing = pack_json(pack, list_path);
    Bones bones = read_bones(rig, pack_bytes(pack, model));
    Bytes body = pack_bytes(pack, overlay->to);
    Clips clips = read_clips(listing, body, bones.count);
    const Json *keep = json_get(hold_spec, "keep");
    for (size_t i = 0; i < keep->count; i++) {
        NEED(clip_find(&clips, keep->items[i]->text), "%s: the hold keeps %s, which the figure lacks", overlay->file,
             keep->items[i]->text);
    }
    Hold hold = hold_read(hold_spec, &bones, pack_bytes(pack, model));
    retime(spec, &bones, &clips, overlay->file);
    Clips moved = adjusted(spec, &bones, &clips, overlay->file);
    for (size_t i = 0; i < clips.count; i++) {
        clips.items[i].frames = armed(&hold, keep, &bones, clips.items[i].name, &clips.items[i].frames);
    }
    const Clip *idle = clip_find(&clips, "idle_breath");
    NEED(idle && idle->frames.count, "%s: the hold needs idle_breath", overlay->file);
    const Place *pose = idle->frames.items[0], *bind = world_of(bones.parents, pose, bones.count);
    aim_tags(rig, &bones, bind, hold_seat(&hold, &bones, pose));
    Bytes bound = moved_model(pack_bytes(pack, model), &bones, world_of(bones.parents, bones.rest, bones.count), bind, pose);
    author(spec, &bones, &clips, overlay->file);
    for (size_t i = 0; i < moved.count; i++) {
        clip_find(&clips, moved.items[i].name)->frames = armed(&hold, keep, &bones, moved.items[i].name, &moved.items[i].frames);
    }
    for (size_t i = 0; i < COUNT(STEPS); i++) {
        Clip *clip = clip_find(&clips, STEPS[i]);
        if (clip) {
            clip->frames = in_stride(&bones, &clip->frames);
        }
    }
    Bytes written = write_clips(listing, body, &clips, bones.count);
    rewrite(pack, overlay, overlay->to, written);
    rewrite(pack, overlay, list_path, json_write(listing, false));
    rewrite(pack, overlay, rig_path, json_write(rig, false));
    rewrite(pack, overlay, model, bound);
    catalog_refresh_moves(pack, fighter);
}
