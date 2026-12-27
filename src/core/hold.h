/* The weapon hold: inverse kinematics put the right palm on a grip and the left palm on a foregrip.
 *
 * Directions and offsets are in the axes of the model, which faces its line of fire: x is the left of the figure, y is up and z is
 * forward. No lean and no turn of the torso takes the weapon off that line. A clip may twist the torso far from it, as a side step
 * does, so the chest keeps only a small sway to each side and stays within the reach of both arms. The grip hangs from the right
 * shoulder and the foregrip from the grip, both in lengths of an arm, so one hold fits figures of any size. A palm is the middle of
 * the vertices of a hand, read from the model.
 *
 * A hand joint carries its palm. Each hand points from its wrist to its palm the way the hold states and keeps that facing, so the
 * weapon never rolls with the arm that the source clip had.
 *
 * A figure may draw its hands as the far end of the forearm. The arm then reaches with the palm itself, the support hand keeps the
 * wrist of the rest pose, and the right hand joint, which draws nothing, only carries the weapon. */
#ifndef CORE_HOLD_H
#define CORE_HOLD_H

#include "core/json.h"
#include "core/space.h"

typedef struct {
    const char *const *names;
    const int *parents;
    size_t count;
    const Place *rest;
} Bones;

enum { RIGHT, LEFT };

typedef struct {
    Vec grip, foregrip, bend, fingers[2];
    double blade;
    bool on_forearm; /* the forearm carries the palm and not the hand */
    Vec palms[2];    /* of the right and of the left hand, each in the space of the joint that carries it */
} Hold;

/* Reads the hold of an overlay, and the palms from the model file that the figure has. */
[[nodiscard]] Hold hold_read(const Json *spec, const Bones *bones, Bytes model);
/* The pose with the weapon in both hands. */
[[nodiscard]] Place *hold_pose(const Hold *hold, const Bones *bones, const Place *pose);
/* The right palm in the space of the right hand joint in a held pose, where the weapon sits. */
[[nodiscard]] Vec hold_seat(const Hold *hold, const Bones *bones, const Place *pose);

#endif
