/* The heroes as the scenes of the story show them, on the joints of a fighter.
 *
 * A scene has a model of its own for each hero, with six times the faces of the body in a match and up to 50 joints for the face, the hair and
 * the fingers. It has no clip of a fight. With no joint turned both skeletons stand straight and face -y, and one scale lays the joints of
 * the scene within a few units of those of the fighter. So the body of the scene is taken as it stands straight, scaled to the height of a
 * fighter, and each vertex then follows the joint of the fighter that stands for its own. A joint that a fighter lacks folds onto the
 * nearest one above it that he has.
 *
 * The story has further models of the same bodies. Object 543 is the mesh of 519, and 542 the body of 513 about other pivots. 523 and 528 are
 * 541 and 529 with a pistol in the hand, and 524 has its chest and its head on the pelvis. None of them shows more than the rows here. */
#include <math.h>

#include "games/turok3/turok3.h"

/* A fighter from the sole to the crown as he stands straight, in units of the source. The plumes and tails over a head do not count. */
static const double SOLE = -9.42, CROWN = 121.05;
static const double HEAD_AHEAD = 3.5; /* how far the head of a fighter stands before that of the scene */
/* How far each link of a hand turns in, in degrees: a scene shows an open hand and a fighter holds a weapon. */
static const double FINGER[] = {62, 85}, THUMB[] = {15, 50};

/* The right hand joint of a fighter carries the weapon and no skin, so the right hand folds onto the forearm. */
#define LEFT_LEG(at) {(at), "thigh_l"}, {(at) + 1, "shin_l"}, {(at) + 2, "foot_l"}
#define RIGHT_LEG(at) {(at), "thigh_r"}, {(at) + 1, "shin_r"}, {(at) + 2, "foot_r"}
#define LEFT_ARM(at) {(at), "clavicle_l"}, {(at) + 1, "upper_arm_l"}, {(at) + 2, "forearm_l"}, {(at) + 3, "hand_l"}
#define RIGHT_ARM(at) {(at), "clavicle_r"}, {(at) + 1, "upper_arm_r"}, {(at) + 2, "forearm_r"}

static const SceneRig WARRIORS = {
    {{1, "pelvis"}, LEFT_LEG(3), {8, "chest"}, RIGHT_ARM(11), {22, "head"}, LEFT_ARM(35), RIGHT_LEG(46)}, {{15, 17, 19}, {39, 41, 43}}};
/* The same without the two loose locks or the brows. */
static const SceneRig SPARE = {
    {{1, "pelvis"}, LEFT_LEG(3), {8, "chest"}, RIGHT_ARM(11), {22, "head"}, LEFT_ARM(33), RIGHT_LEG(44)}, {{15, 17, 19}, {37, 39, 41}}};
static const SceneRig JOSEPH = {
    {{1, "pelvis"}, LEFT_LEG(2), {7, "chest"}, {9, "head"}, RIGHT_ARM(15), LEFT_ARM(24), RIGHT_LEG(33)}, {{20, 22, 19}, {29, 31, 28}}};
static const SceneRig JOSHUA = {
    {{1, "pelvis"}, LEFT_LEG(2), {7, "chest"}, {10, "head"}, RIGHT_ARM(19), LEFT_ARM(28), RIGHT_LEG(37)}, {{24, 26, 23}, {33, 35, 32}}};

const SceneLook TUROK3_SCENES[SCENE_LOOKS] = {
    {"danielle", "story", "Story Danielle", 519, 50, &WARRIORS},
    {"danielle", "civilian", "Civilian Danielle", 520, 48, &SPARE},
    {"joseph", "story", "Story Joseph", 541, 39, &JOSEPH},
    {"joseph", "civilian", "Civilian Joseph", 521, 37, &JOSEPH},
    {"joshua", "story", "Story Joshua", 529, 45, &JOSHUA},
    {"adon", "story", "Story Adon", 513, 50, &WARRIORS},
    {"adon", "dark", "Dark Adon", 571, 48, &SPARE}, /* as the last scene shows her: black, with pale eyes */
};

/* The enemies as the story fights them. Each stands straight in its rest once no joint is turned, but for the hunch of the beasts. The joints
 * of a side run from the body outward, right before left. The Legionnaire has a blade for its left forearm, so that arm ends there. The
 * bodies with a weapon in the hand are further ones of the same objects, but Spawn and his Grunt have no body without. The texture of the
 * blades on the wrists of the Lost One also makes the straps on its chest, which stay. */
const EnemyLook TUROK3_ENEMIES[ENEMY_LOOKS] = {
    {"spawn", 687, 22, {0, 7, 19, {{4, 5, 6}, {1, 2, 3}}, {{12, 13, 14, 15}, {8, 9, 10, 11}}, {16, 17}, {637, 639, 641}, 0, 0}},
    {"spawn_grunt", 688, 20, {0, 7, 17, {{4, 5, 6}, {1, 2, 3}}, {{12, 13, 14, 15}, {8, 9, 10, 11}}, {0}, {430, 645}, 0, 0}},
    {"guard", 690, 18, {0, 4, 5, {{15, 16, 17}, {1, 2, 3}}, {{7, 8, 9, 10}, {11, 12, 13, 14}}, {0}, {0}, 0, 0}},
    {"warrior", 707, 19, {0, 5, 7, {{16, 17, 18}, {1, 2, 3}}, {{8, 9, 10, 11}, {12, 13, 14, 15}}, {0}, {0}, 0, 0}},
    {"ancient", 679, 17, {0, 4, 5, {{14, 15, 16}, {1, 2, 3}}, {{6, 7, 8, 9}, {10, 11, 12, 13}}, {0}, {0}, 0, 0}},
    {"legionnaire", 684, 22, {0, 7, 18, {{4, 5, 6}, {1, 2, 3}}, {{11, 12, 13, 14}, {8, 9, 10, -1}}, {0}, {0}, 0, 0}},
    {"magmite", 685, 24, {0, 7, 18, {{4, 5, 6}, {1, 2, 3}}, {{13, 14, 15, 16}, {8, 9, 10, 11}}, {0}, {0}, 0, 0}},
    {"lost_one", 680, 17, {0, 4, 5, {{14, 15, 16}, {1, 2, 3}}, {{6, 7, 8, 9}, {10, 11, 12, 13}}, {0}, {0}, 623, 0}},
    {"infestoid", 696, 24, {0, 9, 10, {{5, 7, 8}, {1, 3, 4}}, {{13, 14, 15, 16}, {20, 21, 22, 23}}, {0}, {0}, 0, 12}},
    {"swat", 703, 18, {0, 4, 5, {{15, 16, 17}, {1, 2, 3}}, {{7, 8, 9, 10}, {11, 12, 13, 14}}, {0}, {0}, 0, 0}},
};

/* The scene joints as they stand straight with closed hands. */
static const Place *stand_straight(const SceneRig *rig, const int *parents, const Place *rest, size_t joints)
{
    Place *pose = mem(joints, sizeof *pose);
    for (size_t i = 0; i < joints; i++) {
        pose[i] = (Place){parents[i] < 0 ? (Vec){{0}} : rest[i].at, NO_TURN};
    }
    for (int hand = 0; hand < 2; hand++) {
        for (int finger = 0; finger < SCENE_FINGERS; finger++) {
            const double *const turns = finger == SCENE_FINGERS - 1 ? THUMB : FINGER;
            const int first = rig->fingers[hand][finger];
            NEED(first > 0 && (size_t)first < joints, "a scene of %zu joints has no finger %d", joints, first);
            for (size_t i = (size_t)first; i < joints; i++) {
                if ((int)i == first || parents[i] == first) {
                    const double half = (hand ? 1 : -1) * turns[(int)i != first] * (M_PI / 180) / 2;
                    pose[i].turn = (Quat){{0, sin(half), 0, cos(half)}};
                }
            }
        }
    }
    return world_of(parents, pose, joints);
}

/* The joint of the fighter that each joint of the scene stands for. */
static const int *folded(const SceneRig *rig, const int *parents, size_t joints, const char *const *names, size_t count)
{
    int *out = mem(joints, sizeof *out);
    for (size_t i = 0; i < joints; i++) {
        out[i] = parents[i] < 0 ? joint_index(names, count, "pelvis") : out[parents[i]];
        for (size_t k = 0; k < SCENE_CORE; k++) {
            if (rig->core[k].joint == (int)i) {
                out[i] = joint_index(names, count, rig->core[k].name);
            }
        }
    }
    return out;
}

static size_t core_of(const SceneRig *rig, const char *name, size_t joints)
{
    for (size_t k = 0; k < SCENE_CORE; k++) {
        if (!strcmp(rig->core[k].name, name)) {
            NEED(rig->core[k].joint > 0 && (size_t)rig->core[k].joint < joints, "a scene of %zu joints has no %s", joints, name);
            return (size_t)rig->core[k].joint;
        }
    }
    fail("a scene names no %s", name);
}

Batches scene_onto(const SceneRig *rig, const Batches *scene, const int *parents, const Place *rest, size_t joints, const char *const *names,
                   const Place *stands, size_t count)
{
    const Place *world = stand_straight(rig, parents, rest, joints);
    const int *owners = folded(rig, parents, joints, names, count), head = joint_index(names, count, "head");
    const int skull = (int)core_of(rig, "head", joints);
    const Vec from = world[core_of(rig, "pelvis", joints)].at, to = stands[joint_index(names, count, "pelvis")].at;
    double low = INFINITY, high = -INFINITY;
    Batches out = {0};
    for (size_t i = 0; i < scene->count; i++) {
        Batch batch = scene->items[i];
        batch.corners = mem(batch.corner_count, sizeof *batch.corners);
        for (size_t k = 0; k < batch.corner_count; k++) {
            Corner corner = scene->items[i].corners[k];
            NEED(corner.joint >= 0 && (size_t)corner.joint < joints, "a vertex of a scene follows the joint %d of %zu", corner.joint, joints);
            const Place joint = world[corner.joint];
            corner.position = vec_add(joint.at, quat_rotate(joint.turn, corner.position));
            corner.normal = quat_rotate(joint.turn, corner.normal);
            low = fmin(low, corner.position.v[2]);
            high = corner.joint == skull ? fmax(high, corner.position.v[2]) : high;
            const int above = parents[corner.joint];
            /* the links of a braid or of a tail hang on one another, and all of a face hangs on the skull */
            corner.loose = owners[corner.joint] == head && corner.joint != skull && above != skull;
            corner.joint = owners[corner.joint];
            batch.corners[k] = corner;
        }
        PUSH(&out, batch);
    }
    NEED(high > low, "a scene shows no head over its feet");
    const double scale = (CROWN - SOLE) / (high - low);
    for (size_t i = 0; i < out.count; i++) {
        for (size_t k = 0; k < out.items[i].corner_count; k++) {
            Corner *corner = &out.items[i].corners[k];
            const double *at = corner->position.v;
            Vec place = {{to.v[0] + (at[0] - from.v[0]) * scale, to.v[1] + (at[1] - from.v[1]) * scale, SOLE + (at[2] - low) * scale}};
            if (corner->joint == head) {
                place = vec_add(place, (Vec){{stands[head].at.v[0] - to.v[0], -HEAD_AHEAD, 0}});
            }
            corner->position = vec_minus(place, stands[corner->joint].at);
        }
    }
    return out;
}
