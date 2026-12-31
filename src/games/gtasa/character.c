/* The skinned figures of this game, put together from the meshes and animations of the disc.
 *
 * The player is made of body parts: each has its own mesh and its own bind matrices over one skeleton, and a piece of clothing lies on the
 * skin under it where its texture is clear. The disc has z up and its clips face +y, so the root of every pose turns half round to face -y,
 * the form that the figure writer reads. The feet of the bind pose stand at 0. */
#include <math.h>

#include "core/number.h"
#include "games/gtasa/gtasa.h"

/* Bone id of the game to the joint name of the pack. A skeleton may hold a part of them. */
static const struct {
    int id;
    const char *name;
} JOINTS[] = {
    {0, "root"},          {1, "pelvis"},        {2, "spine"},          {3, "chest"},         {4, "neck"},          {5, "head"},
    {303, "head_end"},    {8, "jaw"},           {6, "brow_l"},         {7, "brow_r"},        {31, "clavicle_l"},   {32, "upper_arm_l"},
    {33, "forearm_l"},    {34, "hand_l"},       {35, "finger_l"},      {36, "finger_tip_l"}, {304, "finger_end_l"}, {302, "breast_l"},
    {21, "clavicle_r"},   {22, "upper_arm_r"},  {23, "forearm_r"},     {24, "hand_r"},       {25, "finger_r"},     {26, "finger_tip_r"},
    {305, "finger_end_r"}, {301, "breast_r"},   {201, "belly"},        {41, "thigh_l"},      {42, "shin_l"},       {43, "foot_l"},
    {44, "toe_l"},        {306, "toe_end_l"},   {51, "thigh_r"},       {52, "shin_r"},       {53, "foot_r"},       {54, "toe_r"},
    {307, "toe_end_r"},
};

/* The two helper bones of the upper arms. Their tracks are made for another bind pose and fold the chest of the player, so they keep the
 * bind pose. */
static bool keeps_still(int bone) { return bone == 301 || bone == 302; }

static const char *joint_name(int id)
{
    for (size_t i = 0; i < COUNT(JOINTS); i++) {
        if (JOINTS[i].id == id) {
            return JOINTS[i].name;
        }
    }
    fail("the bone %d has no joint name", id);
}

/* The rotation of a matrix of rows that turns column vectors. */
static Quat quat_of(const double r[static 3][3])
{
    double trace = r[0][0] + r[1][1] + r[2][2];
    if (trace > 0) {
        double s = 2 * sqrt(trace + 1);
        return quat_unit((Quat){{(r[2][1] - r[1][2]) / s, (r[0][2] - r[2][0]) / s, (r[1][0] - r[0][1]) / s, s / 4}});
    }
    int i = r[1][1] > r[0][0] ? 1 : 0;
    i = r[2][2] > r[i][i] ? 2 : i;
    int j = (i + 1) % 3, k = (i + 2) % 3;
    double s = 2 * sqrt(fmax(r[i][i] - r[j][j] - r[k][k] + 1, 0));
    Quat out = {.v = {[3] = (r[k][j] - r[j][k]) / s}};
    out.v[i] = s / 4;
    out.v[j] = (r[j][i] + r[i][j]) / s;
    out.v[k] = (r[k][i] + r[i][k]) / s;
    return quat_unit(out);
}

/* A point of model space, or a direction with move 0, in the space of a bone. */
static Vec bone_point(const double *inverse, Vec p, double move)
{
    Vec out;
    for (int axis = 0; axis < 3; axis++) {
        double parts[] = {inverse[axis] * p.v[0], inverse[4 + axis] * p.v[1], inverse[8 + axis] * p.v[2]};
        out.v[axis] = total(parts, 3) + move * inverse[12 + axis];
    }
    return out;
}

/* Where a bone stands in the bind pose. The rows of its matrix are the inverse of its rotation, and the fourth number of each row is not
 * part of it. */
static Place world_bind(const double *inverse)
{
    double back[3][3];
    Place out;
    for (int row = 0; row < 3; row++) {
        double parts[3];
        for (int axis = 0; axis < 3; axis++) {
            back[row][axis] = inverse[4 * row + axis];
            parts[axis] = back[row][axis] * inverse[12 + axis];
        }
        out.at.v[row] = -total(parts, 3);
    }
    out.turn = quat_of(back);
    return out;
}

/* The bind pose of each bone in the space of its parent. A root stays in model space. */
static Place *local_rest(const Bone *bones, size_t count)
{
    Place *out = mem(count, sizeof *out);
    for (size_t i = 0; i < count; i++) {
        out[i] = world_bind(bones[i].inverse);
        if (bones[i].parent >= 0) {
            Place base = world_bind(bones[bones[i].parent].inverse);
            Quat back = quat_inverse(base.turn);
            out[i].at = quat_rotate(back, vec_minus(out[i].at, base.at));
            out[i].turn = quat_unit(quat_multiply(back, out[i].turn));
        }
    }
    return out;
}

/* A pose with every bone that has a track set as the track says at a time. The root turns half round. */
static Place *pose_at(const Bone *bones, size_t count, const Place *under, const Animation *animation, double time)
{
    Place *out = mem(count, sizeof *out);
    for (size_t i = 0; i < count; i++) {
        out[i] = under[i];
        const BoneTrack *track = keeps_still(bones[i].id) ? nullptr : animation_track(animation, bones[i].id);
        if (!track) {
            continue;
        }
        bool moves;
        Place sampled = track_sample(track, time, &moves);
        out[i].turn = sampled.turn;
        out[i].at = moves ? sampled.at : out[i].at;
        if (bones[i].parent < 0) {
            out[i].at = (Vec){{-out[i].at.v[0], -out[i].at.v[1], out[i].at.v[2]}};
            out[i].turn = quat_unit(quat_multiply((Quat){{0, 0, 1, 0}}, out[i].turn));
        }
    }
    return out;
}

/* A clip at the rate of the pack. A loop loses the way that its root walks, so it runs on the spot. lift stands the feet at 0. A
 * rider counts from its seat instead, whose wheels stand there. */
static Poses clip_frames(const Bone *bones, size_t count, const Place *under, const ClipSource *clip, double lift)
{
    Poses out = {0};
    size_t frames = animation_frames(clip->animation);
    if (clip->seat > 0) { /* a rider sits on its seat where the clip does not move it */
        Place *seated = mem(count, sizeof *seated);
        memcpy(seated, under, count * sizeof *seated);
        seated[0].at = (Vec){0};
        under = seated;
    }
    for (size_t i = 0; i < frames; i++) {
        PUSH(&out, pose_at(bones, count, under, clip->animation, (double)i * frame_ticks()));
    }
    Vec first = out.items[0][0].at, last = out.items[frames - 1][0].at;
    for (size_t i = 0; i < frames; i++) {
        double *at = out.items[i][0].at.v, share = frames > 1 ? (double)i / (double)(frames - 1) : 0;
        if (clip_loops(clip->name)) {
            at[0] -= (last.v[0] - first.v[0]) * share;
            at[1] -= (last.v[1] - first.v[1]) * share;
        }
        at[2] += clip->seat > 0 ? clip->seat : lift;
    }
    return out;
}

/* One mesh with its corners in the space of the bone that each follows. */
static Batch batch_of(const SkinnedMesh *mesh, int texture)
{
    Batch out = {.skin = {.texture = texture}, .colour = {255, 255, 255, 255}, .corners = mem(mesh->count, sizeof *out.corners),
                 .corner_count = mesh->count, .faces = mesh->faces};
    for (size_t i = 0; i < mesh->count; i++) {
        const Corner *corner = &mesh->items[i];
        const double *inverse = mesh->bones[corner->joint].inverse;
        out.corners[i] = *corner;
        out.corners[i].position = bone_point(inverse, corner->position, 1);
        out.corners[i].normal = bone_point(inverse, corner->normal, 0);
    }
    return out;
}

/* Adds the names of a joint and of all that hangs on it. */
static void add_below(Texts *out, const char *const *names, const int *parents, size_t count, const char *top)
{
    for (size_t i = 0; i < count; i++) {
        int at = (int)i;
        while (at >= 0 && strcmp(names[at], top)) {
            at = parents[at];
        }
        if (at >= 0) {
            PUSH(out, names[i]);
        }
    }
}

Figure gtasa_figure(const char *id, const char *title, const SkinnedMesh *parts, const int *numbers, size_t count,
                    const FigureTexture *textures, const ClipSource *clips, size_t clip_count, const Framing *face,
                    const Animation *still)
{
    const Bone *bones = parts[0].bones;
    size_t joints = parts[0].bone_count;
    const char **names = mem(joints, sizeof *names);
    int *parents = mem(joints, sizeof *parents);
    Figure out = {.id = id, .title = title, .metres = 1, .joints = names, .parents = parents, .joint_count = joints,
                  .textures = textures, .texture_count = count, .hand = "hand_r", .head = "head", .chest = "chest",
                  .fraction_uvs = true, .cuts = CUTS_FLESH, .face = face};
    for (size_t i = 0; i < joints; i++) {
        names[i] = joint_name(bones[i].id);
        parents[i] = bones[i].parent;
    }
    for (size_t p = 0; p < count; p++) {
        NEED(parts[p].bone_count == joints, "the parts do not share one skeleton");
        for (size_t i = 0; i < joints; i++) {
            NEED(parts[p].bones[i].id == bones[i].id && parts[p].bones[i].parent == bones[i].parent,
                 "the parts do not share one skeleton");
        }
        PUSH(&out.batches, batch_of(&parts[p], numbers[p]));
    }
    const Animation *idle = nullptr;
    for (size_t i = 0; i < clip_count; i++) {
        idle = !strcmp(clips[i].name, "idle_breath") ? clips[i].animation : idle;
    }
    NEED(idle && animation_track(idle, 0), "%s has no idle clip that places the root", id);
    /* The mesh stands in model space and the clips turn its root, so the bind pose takes the root of the idle clip. Each clip lies over
     * the first frame of the idle clip, so a clip of the upper body keeps the legs standing. */
    Place *rest = local_rest(bones, joints);
    rest[0] = pose_at(bones, joints, rest, idle, 0)[0];
    const Place *under = pose_at(bones, joints, rest, idle, 0);
    out.rest = rest;
    out.stance = rest; /* the source binds a figure that stands with its arms out */
    double lift = -figure_lowest(&out);
    rest[0].at.v[2] += lift;
    out.clips = mem(clip_count, sizeof *out.clips);
    out.clip_count = clip_count;
    for (size_t i = 0; i < clip_count; i++) {
        out.clips[i] = (FigureClip){clips[i].name, clips[i].animation->number, clip_frames(bones, joints, under, &clips[i], lift)};
    }
    if (still) {
        const Poses shown = clip_frames(bones, joints, under, &(ClipSource){"still", still, 0}, lift);
        out.still = still_of(id, face, &shown, joints);
    }
    static const Masses masses = {.pelvis = 10, .chest = 18, .head = 4.5, .upper_arm = 1.8, .forearm = 1.2, .hand = 0.5,
                                  .thigh = 7.5, .shin = 3.5, .foot = 1};
    out.bodies = human_bodies(&masses);
    out.body_count = BODY_COUNT;
    Texts upper = {0}, lower = {0};
    add_below(&upper, names, parents, joints, "spine");
    add_below(&lower, names, parents, joints, "thigh_l");
    add_below(&lower, names, parents, joints, "thigh_r");
    out.upper = upper.items;
    out.upper_count = upper.count;
    out.lower = lower.items;
    out.lower_count = lower.count;
    return out;
}

Batches gtasa_body(const Figure *figure, const SkinnedMesh *mesh, int texture)
{
    NEED(mesh->bone_count == figure->joint_count, "%s has %zu joints and his other body %zu", figure->id, figure->joint_count,
         mesh->bone_count);
    for (size_t i = 0; i < mesh->bone_count; i++) {
        NEED(!strcmp(joint_name(mesh->bones[i].id), figure->joints[i]) && mesh->bones[i].parent == figure->parents[i],
             "the bodies of %s do not share one skeleton", figure->id);
    }
    Batches out = {0};
    PUSH(&out, batch_of(mesh, texture));
    return out;
}
