#include "core/swing.h"

#include <math.h>

#include "core/skin.h"

/* How far a bone may shrink or grow along itself. More tears the skin at the joint, and less pulls it thin. */
static const double LEAST = 0.75, MOST = 1.35;

enum { PART_PELVIS, PART_CHEST, PART_HEAD, PART_LEGS, PART_ARMS = PART_LEGS + SWING_SIDES * SWING_LEG,
       PARTS = PART_ARMS + SWING_SIDES * SWING_ARM };

static const char *const PART_NAMES[PARTS] = {
    "pelvis",     "chest",       "head",      "thigh_r", "shin_r",     "foot_r",      "thigh_l",   "shin_l", "foot_l",
    "clavicle_r", "upper_arm_r", "forearm_r", "hand_r",  "clavicle_l", "upper_arm_l", "forearm_l", "hand_l",
};

/* How the vertices of one part move: about from, turned, scaled, stretched along a way and set down at to. */
typedef struct {
    Vec from, to, along;
    double rows[3][3];
    double scale, stretch;
} Move;

/* What the moves are made of. */
typedef struct {
    const SwingRig *rig;
    const Place *world, *stands;
    int source[PARTS]; /* the joint of the body, or -1 */
    int target[PARTS]; /* the joint of the fighter */
    double scale;
    double soles[SWING_SIDES], grounds[SWING_SIDES]; /* how far each foot reaches under its joint, in units of the fighter: as it is, and as it shall */
    Vec palms[SWING_SIDES], goals[SWING_SIDES]; /* the ways from each elbow to the palm, of the body and of the fighter as he stands straight */
} Fit;

static int part_leg(int side, int link) { return PART_LEGS + side * SWING_LEG + link; }
static int part_arm(int side, int link) { return PART_ARMS + side * SWING_ARM + link; }

static Vec unit_of(Vec a)
{
    const double length = vec_length(a);
    NEED(length > 1e-9, "a bone of a body has no length");
    return vec_scaled(a, 1 / length);
}

static const double STUMP = 0.5; /* the share of the forearm within which an arm that ends has no hand */

static double bounded(double stretch) { return fmin(fmax(stretch, LEAST), MOST); }

/* The smallest turn from one direction to another. */
static Quat turn_between(Vec from, Vec to)
{
    const Vec a = unit_of(from), b = unit_of(to), axis = vec_cross(a, b);
    const double w = 1 + vec_dot(a, b);
    NEED(w > 1e-3, "a bone of a body points away from that of the fighter");
    return quat_unit((Quat){{axis.v[0], axis.v[1], axis.v[2], w}});
}

static Vec by_rows(const double rows[static 3][3], Vec v)
{
    return (Vec){{rows[0][0] * v.v[0] + rows[0][1] * v.v[1] + rows[0][2] * v.v[2], rows[1][0] * v.v[0] + rows[1][1] * v.v[1] + rows[1][2] * v.v[2],
                  rows[2][0] * v.v[0] + rows[2][1] * v.v[1] + rows[2][2] * v.v[2]}};
}

static Vec source_at(const Fit *fit, int part) { return fit->world[fit->source[part]].at; }
static Vec target_at(const Fit *fit, int part) { return fit->stands[fit->target[part]].at; }
static Vec between(Vec a, Vec b) { return vec_scaled(vec_add(a, b), 0.5); }

static Vec moved(const Move *move, Vec at)
{
    const Vec turned = vec_scaled(by_rows(move->rows, vec_minus(at, move->from)), move->scale);
    return vec_add(vec_add(turned, vec_scaled(move->along, vec_dot(turned, move->along) * (move->stretch - 1))), move->to);
}

/* The axes of a torso: up from the hips to the shoulders, and across from the right shoulder to the left one. */
static void torso_axes(Vec up, Vec across, Vec out[static 3])
{
    out[2] = unit_of(up);
    out[0] = unit_of(vec_minus(across, vec_scaled(out[2], vec_dot(across, out[2]))));
    out[1] = vec_cross(out[2], out[0]);
}

static Move torso_move(const Fit *fit)
{
    const int hip_r = part_leg(SWING_RIGHT, SWING_THIGH), hip_l = part_leg(SWING_LEFT, SWING_THIGH);
    const int arm_r = part_arm(SWING_RIGHT, SWING_UPPER_ARM), arm_l = part_arm(SWING_LEFT, SWING_UPPER_ARM);
    Move out = {.from = between(source_at(fit, hip_r), source_at(fit, hip_l)), .to = between(target_at(fit, hip_r), target_at(fit, hip_l)),
                .scale = fit->scale};
    const Vec up = vec_minus(between(source_at(fit, arm_r), source_at(fit, arm_l)), out.from);
    const Vec goal = vec_minus(between(target_at(fit, arm_r), target_at(fit, arm_l)), out.to);
    Vec have[3], want[3];
    torso_axes(up, vec_minus(source_at(fit, arm_l), source_at(fit, arm_r)), have);
    torso_axes(goal, vec_minus(target_at(fit, arm_l), target_at(fit, arm_r)), want);
    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 3; column++) {
            for (int axis = 0; axis < 3; axis++) {
                out.rows[row][column] += want[axis].v[row] * have[axis].v[column];
            }
        }
    }
    out.along = want[2];
    out.stretch = bounded(vec_length(goal) / (fit->scale * vec_length(up)));
    return out;
}

/* The forearm of a fighter as he stands straight. The right hand joint is the pivot of the weapon and lies off the arm, so the right forearm is
 * the mirror of the left one. */
static Vec forearm_of(const Fit *fit, int side)
{
    Vec out = vec_minus(target_at(fit, part_arm(SWING_LEFT, SWING_HAND)), target_at(fit, part_arm(SWING_LEFT, SWING_FOREARM)));
    out.v[0] = side == SWING_RIGHT ? -out.v[0] : out.v[0];
    return out;
}

/* A bone that points and stretches from the way that it has to the way that it shall have. */
static Move bone_move(const Fit *fit, int part, Vec way, Vec goal)
{
    Move out = {.from = source_at(fit, part), .to = target_at(fit, part), .along = unit_of(goal), .scale = fit->scale,
                .stretch = bounded(vec_length(goal) / (fit->scale * vec_length(way)))};
    quat_rows(turn_between(way, goal), out.rows);
    return out;
}

static Move limb_move(const Fit *fit, int part, int ahead)
{
    return bone_move(fit, part, vec_minus(source_at(fit, ahead), source_at(fit, part)), vec_minus(target_at(fit, ahead), target_at(fit, part)));
}

/* A foot stands flat as it did. It grows or shrinks to the ground, and moves the rest of the way. The joint of a beast may lie under its foot. */
static Move foot_move(const Fit *fit, int side)
{
    const int part = part_leg(side, SWING_FOOT);
    const double have = fit->soles[side], want = fit->grounds[side];
    Move out = {.from = source_at(fit, part), .to = target_at(fit, part), .along = {{0, 0, 1}}, .scale = fit->scale,
                .stretch = have > 0 && want > 0 ? bounded(want / have) : 1};
    out.to.v[2] += have * out.stretch - want;
    quat_rows(NO_TURN, out.rows);
    return out;
}

static void make_moves(const Fit *fit, Move out[static PARTS])
{
    const Move torso = torso_move(fit);
    out[PART_PELVIS] = out[PART_CHEST] = torso;
    /* the head keeps its size, and only its place follows the stretch of the torso */
    Move head = torso;
    head.from = source_at(fit, PART_HEAD);
    head.to = moved(&torso, head.from);
    head.stretch = 1;
    out[PART_HEAD] = head;
    for (int side = 0; side < SWING_SIDES; side++) {
        out[part_leg(side, SWING_THIGH)] = limb_move(fit, part_leg(side, SWING_THIGH), part_leg(side, SWING_SHIN));
        out[part_leg(side, SWING_SHIN)] = limb_move(fit, part_leg(side, SWING_SHIN), part_leg(side, SWING_FOOT));
        out[part_leg(side, SWING_FOOT)] = foot_move(fit, side);
        out[part_arm(side, SWING_CLAVICLE)] = torso;
        const int forearm = part_arm(side, SWING_FOREARM), hand = part_arm(side, SWING_HAND);
        out[part_arm(side, SWING_UPPER_ARM)] = limb_move(fit, part_arm(side, SWING_UPPER_ARM), forearm);
        out[forearm] = out[hand] = bone_move(fit, forearm, fit->palms[side], fit->goals[side]);
    }
}

static void check_joint(int joint, size_t joints, int part)
{
    NEED(joint >= 0 && (size_t)joint < joints, "a body of %zu joints has no %s", joints, PART_NAMES[part]);
}

static void read_rig(Fit *fit, const SwingRig *rig, size_t joints, const SwingGoal *goal)
{
    const int hands[SWING_SIDES] = {part_arm(SWING_RIGHT, SWING_HAND), part_arm(SWING_LEFT, SWING_HAND)};
    fit->source[PART_PELVIS] = rig->pelvis;
    fit->source[PART_CHEST] = rig->chest;
    fit->source[PART_HEAD] = rig->head;
    for (int side = 0; side < SWING_SIDES; side++) {
        for (int link = 0; link < SWING_LEG; link++) {
            fit->source[part_leg(side, link)] = rig->legs[side][link];
        }
        for (int link = 0; link < SWING_ARM; link++) {
            fit->source[part_arm(side, link)] = rig->arms[side][link];
        }
    }
    for (int part = 0; part < PARTS; part++) {
        fit->target[part] = joint_index(goal->names, goal->count, PART_NAMES[part]);
        if (fit->source[part] >= 0 || (part != hands[SWING_RIGHT] && part != hands[SWING_LEFT])) {
            check_joint(fit->source[part], joints, part);
        }
    }
}

/* The part that carries each joint of the body, or -1 for one above every part. */
static int *parts_of(const Fit *fit, const int *parents, size_t joints)
{
    int *out = mem(joints, sizeof *out);
    for (size_t i = 0; i < joints; i++) {
        out[i] = parents[i] < 0 ? -1 : fit->rig->second_head && fit->rig->second_head == (int)i ? PART_HEAD : out[parents[i]];
        for (int part = 0; part < PARTS; part++) {
            out[i] = fit->source[part] == (int)i ? part : out[i];
        }
    }
    return out;
}

/* Whether a face belongs to the weapon in the hand or to a blade on a forearm. */
static bool is_held(const Fit *fit, const Batch *batch, const Face *face, const int *parents)
{
    const int hand = fit->source[part_arm(SWING_RIGHT, SWING_HAND)];
    bool textured = false, blade = fit->rig->blades && fit->rig->blades == batch->skin.texture;
    for (int i = 0; i < SWING_HELD; i++) {
        textured = textured || (fit->rig->held_textures[i] && fit->rig->held_textures[i] == batch->skin.texture);
    }
    for (int k = 0; k < 3; k++) {
        const int joint = batch->corners[face->corner[k]].joint;
        blade = blade && (joint == fit->source[part_arm(SWING_RIGHT, SWING_FOREARM)] || joint == fit->source[part_arm(SWING_LEFT, SWING_FOREARM)]);
        for (int i = 0; i < SWING_HELD; i++) {
            if (fit->rig->held_joints[i] && fit->rig->held_joints[i] == joint) {
                return true;
            }
        }
        if (textured && hand >= 0 && (joint == hand || parents[joint] == hand)) {
            return true;
        }
    }
    return blade;
}

/* The faces of a batch without those of the weapon, with the corners that they use. */
static Batch without_held(const Fit *fit, const Batch *batch, const int *parents)
{
    Batch out = *batch;
    int *places = mem(batch->corner_count, sizeof *places);
    memset(places, -1, batch->corner_count * sizeof *places);
    out.corners = mem(batch->corner_count, sizeof *out.corners);
    out.corner_count = 0;
    out.faces = (Faces){0};
    for (size_t f = 0; f < batch->faces.count; f++) {
        Face face = batch->faces.items[f];
        if (is_held(fit, batch, &face, parents)) {
            continue;
        }
        for (int k = 0; k < 3; k++) {
            const int from = face.corner[k];
            if (places[from] < 0) {
                places[from] = (int)out.corner_count;
                out.corners[out.corner_count++] = batch->corners[from];
            }
            face.corner[k] = places[from];
        }
        PUSH(&out.faces, face);
    }
    return out;
}

/* The way from the elbow to the palm of an arm: the middle of the box of its corners that lie within a depth from the far end. */
static Vec palm_way(const Batches *body, const Place *world, const int *parts, int elbow, const int links[static 2], double depth, const char *name)
{
    double far = 0, low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
    size_t count = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < body->count; i++) {
            for (size_t k = 0; k < body->items[i].corner_count; k++) {
                const Corner *corner = &body->items[i].corners[k];
                const int part = parts ? parts[corner->joint] : corner->joint;
                if (part != links[0] && part != links[1]) {
                    continue;
                }
                const Place *place = &world[corner->joint];
                const Vec way = vec_minus(vec_add(place->at, quat_rotate(place->turn, corner->position)), world[elbow].at);
                if (!pass) {
                    far = fmax(far, vec_length(way));
                    continue;
                }
                if (vec_length(way) < far - depth) {
                    continue;
                }
                for (int axis = 0; axis < 3; axis++) {
                    low[axis] = fmin(low[axis], way.v[axis]);
                    high[axis] = fmax(high[axis], way.v[axis]);
                }
                count++;
            }
        }
    }
    NEED(count, "a body shows no %s", name);
    return (Vec){{(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2}};
}

static void set_palms(Fit *fit, const Batches *body, const int *parts, const SwingGoal *goal)
{
    for (int side = 0; side < SWING_SIDES; side++) {
        const int forearm = part_arm(side, SWING_FOREARM), hand = part_arm(side, SWING_HAND), elbow = fit->target[forearm];
        fit->palms[side] = palm_way(body, fit->world, parts, fit->source[forearm], (const int[]){forearm, hand}, goal->hand / fit->scale, PART_NAMES[forearm]);
        const Vec worn = palm_way(goal->worn, goal->idle, nullptr, elbow, (const int[]){elbow, fit->target[hand]}, goal->hand, PART_NAMES[forearm]);
        const Vec bone = forearm_of(fit, side);
        fit->goals[side] = vec_length(worn) < STUMP * vec_length(bone) ? bone : quat_rotate(quat_inverse(goal->idle[elbow].turn), worn);
    }
}

/* How far the corners on a part reach under a joint. */
static double sole_under(const Batches *body, const Place *world, const int *parts, int joint, int part)
{
    double out = -INFINITY;
    for (size_t i = 0; i < body->count; i++) {
        for (size_t k = 0; k < body->items[i].corner_count; k++) {
            const Corner *corner = &body->items[i].corners[k];
            if ((parts ? parts[corner->joint] : corner->joint) == part) {
                const Place *place = &world[corner->joint];
                out = fmax(out, world[joint].at.v[2] - vec_add(place->at, quat_rotate(place->turn, corner->position)).v[2]);
            }
        }
    }
    return out;
}

static void set_soles(Fit *fit, const Batches *body, const int *parts, const SwingGoal *goal)
{
    for (int side = 0; side < SWING_SIDES; side++) {
        const int foot = part_leg(side, SWING_FOOT), target = fit->target[foot];
        fit->soles[side] = fit->scale * sole_under(body, fit->world, parts, fit->source[foot], foot);
        fit->grounds[side] = sole_under(goal->worn, goal->stands, nullptr, target, target);
        NEED(isfinite(fit->soles[side]) && isfinite(fit->grounds[side]), "a body shows no %s", PART_NAMES[foot]);
    }
}

/* Whether a place on the left forearm of a fighter as he stands straight lies past the wrist. */
static bool past_wrist(const Fit *fit, Vec at)
{
    const Vec elbow = target_at(fit, part_arm(SWING_LEFT, SWING_FOREARM)), bone = vec_minus(target_at(fit, part_arm(SWING_LEFT, SWING_HAND)), elbow);
    return vec_dot(vec_minus(at, elbow), bone) >= vec_dot(bone, bone);
}

/* Takes a corner from the forearm to the hand joint, where both lie in the idle clip. */
static void onto_hand(Corner *corner, const Place *idle, int forearm, int hand)
{
    const Quat back = quat_inverse(idle[hand].turn);
    const Vec at = vec_add(idle[forearm].at, quat_rotate(idle[forearm].turn, corner->position));
    corner->position = quat_rotate(back, vec_minus(at, idle[hand].at));
    corner->normal = quat_rotate(back, quat_rotate(idle[forearm].turn, corner->normal));
    corner->joint = hand;
}

static bool is_skull(const SwingRig *rig, int joint) { return joint == rig->head || (rig->second_head && joint == rig->second_head); }

Batches swing_onto(const SwingRig *rig, const Batches *body, const int *parents, const Place *pose, size_t joints, const SwingGoal *goal)
{
    Fit fit = {.rig = rig, .world = world_of(parents, pose, joints), .stands = goal->stands};
    read_rig(&fit, rig, joints, goal);
    double have = 0, want = 0;
    for (int side = 0; side < SWING_SIDES; side++) {
        for (int link = SWING_THIGH; link < SWING_FOOT; link++) {
            have += vec_apart(source_at(&fit, part_leg(side, link)), source_at(&fit, part_leg(side, link + 1)));
            want += vec_apart(target_at(&fit, part_leg(side, link)), target_at(&fit, part_leg(side, link + 1)));
        }
    }
    NEED(have > 0, "the legs of a body have no length");
    fit.scale = want / have;
    const int *parts = parts_of(&fit, parents, joints);
    const int hand_r = part_arm(SWING_RIGHT, SWING_HAND), forearm_r = part_arm(SWING_RIGHT, SWING_FOREARM);
    const int hand_l = part_arm(SWING_LEFT, SWING_HAND), forearm_l = part_arm(SWING_LEFT, SWING_FOREARM);
    Batches bare = {0}, out = {0};
    for (size_t i = 0; i < body->count; i++) {
        Batch batch = body->items[i];
        for (size_t k = 0; k < batch.corner_count; k++) {
            const int joint = batch.corners[k].joint;
            NEED(joint >= 0 && (size_t)joint < joints, "a vertex of a body follows the joint %d of %zu", joint, joints);
        }
        batch = without_held(&fit, &batch, parents);
        if (batch.faces.count) {
            PUSH(&bare, batch);
        }
    }
    set_palms(&fit, &bare, parts, goal);
    set_soles(&fit, &bare, parts, goal);
    Move moves[PARTS];
    make_moves(&fit, moves);
    for (size_t i = 0; i < bare.count; i++) {
        Batch batch = bare.items[i];
        for (size_t k = 0; k < batch.corner_count; k++) {
            Corner *corner = &batch.corners[k];
            const int joint = corner->joint, above = parents[joint], part = parts[joint];
            NEED(part >= 0, "the joint %d of a body hangs on no part of a fighter", joint);
            const Place place = fit.world[joint];
            const Vec at = moved(&moves[part], vec_add(place.at, quat_rotate(place.turn, corner->position)));
            corner->normal = by_rows(moves[part].rows, quat_rotate(place.turn, corner->normal));
            /* the links of a braid hang on one another, and all of a face hangs on the skull */
            corner->loose = part == PART_HEAD && !is_skull(rig, joint) && !is_skull(rig, above);
            const bool wrist = goal->hand_skin && part == forearm_l && fit.source[hand_l] < 0 && past_wrist(&fit, at);
            corner->joint = fit.target[part == hand_r ? forearm_r : part == hand_l ? forearm_l : part];
            corner->position = vec_minus(at, goal->stands[corner->joint].at);
            if (part == hand_l || wrist || (part == hand_r && goal->hand_skin)) {
                onto_hand(corner, goal->idle, corner->joint, fit.target[part == hand_r ? hand_r : hand_l]);
            }
        }
        PUSH(&out, batch);
    }
    NEED(out.count, "a body shows no faces");
    return out;
}
