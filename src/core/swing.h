/* Lays the body of an enemy of the story on the joints of a fighter, bone by bone.
 *
 * An enemy has a build of its own, with a hunch, a snout or legs of a beast, so no single scale lays its joints on those of a fighter.
 * One scale, from the length of the legs, serves the whole body. The torso stays one piece and turns from the hips to the shoulders. Each
 * bone of a limb swings by the smallest turn onto the same bone of the fighter and stretches along itself within bounds. A joint that the
 * rig leaves out rides on the nearest one above it that the rig names. */
#ifndef CORE_SWING_H
#define CORE_SWING_H

#include "core/n64gfx.h"
#include "core/space.h"

enum { SWING_RIGHT, SWING_LEFT, SWING_SIDES };
enum { SWING_THIGH, SWING_SHIN, SWING_FOOT, SWING_LEG };
enum { SWING_CLAVICLE, SWING_UPPER_ARM, SWING_FOREARM, SWING_HAND, SWING_ARM };
enum { SWING_HELD = 3 };

/* The joints of a body that stand for those of a fighter. */
typedef struct {
    int pelvis, chest, head;
    int legs[SWING_SIDES][SWING_LEG];
    int arms[SWING_SIDES][SWING_ARM]; /* the hand is -1 for an arm that ends in its forearm */
    /* A weapon modelled into the right hand is left out, since a fighter holds one of the match. 0 stands for none. */
    int held_joints[SWING_HELD];   /* a face on one of them belongs to the weapon */
    int held_textures[SWING_HELD]; /* and so does a face of the right hand with one of these */
    int blades;                    /* the texture of blades on the forearms, which are left out too. A palm would lie at their tips */
    int second_head;               /* a further head, which turns with the first one, or 0 */
} SwingRig;

/* A fighter: the names of his joints, their places as he stands straight and in his idle clip, and his body of the match. A forearm with its hand
 * points and stretches so that its palm lies where that of worn does in the idle clip, for the hold of the weapon is made for those palms.
 * Each foot reaches as far under its joint as that of worn, so the soles stand on the ground.
 * The palm is the middle of what lies within the depth of a hand from the far end. A stump of worn has none, and the bone counts there.
 *
 * The right hand joint is the pivot of the weapon and lies off the arm. Without hand_skin the right hand of a body follows the forearm. With it
 * the hand follows its joint, and what a left arm without a hand has past the wrist follows the left hand joint. */
typedef struct {
    const char *const *names;
    const Place *stands, *idle;
    size_t count;
    const Batches *worn;
    double hand; /* the depth of a hand, in units of the fighter */
    bool hand_skin;
} SwingGoal;

/* The faces of a body on the joints of a fighter. pose is the stance of the body that counts: its rest with no joint turned, or a frame of a
 * clip where the rest is no stance. */
[[nodiscard]] Batches swing_onto(const SwingRig *rig, const Batches *body, const int *parents, const Place *pose, size_t joints,
                                 const SwingGoal *goal);

#endif
