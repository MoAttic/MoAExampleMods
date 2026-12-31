/* The bones of a figure hold one length in all its clips. A skin is made for one skeleton, and it bends with a joint but does not
 * stretch. Bones of another length pull a hand into its elbow or a head off its neck. */
#ifndef CORE_LIMBS_H
#define CORE_LIMBS_H

#include "core/skin.h"

/* Gives a clip the bones of the figure. A cartridge may keep the clips of several bodies in one set, each with the bones of the body
 * that it was made on. Each joint below a root takes its way to the parent from bones, a pose of the skeleton that the skin was made
 * for, and keeps its turn. A root keeps its path. A clip that moves another joint along its parent is refused. */
void limbs_keep_bones(const char *clip, Poses *frames, const Place *bones, const int *parents, size_t joints);

/* Starts a clip over the place where the figure idles and takes the straight walk along the ground out of it, since the game moves the
 * fighter itself. Sway stays. joint is the one that carries the body through the clip. With level the body also comes to the height of the
 * idle: a ladder clip hangs above the ground and a swimmer lies near to it. */
void limbs_stand_in_place(Poses *frames, const Place *idle, int joint, bool level);

/* Refuses a figure whose upper arm or forearm changes its length in a clip, or is longer on one side than on the other. The pivot of a
 * stray joint is no end of a bone and does not count. */
void limbs_check_arms(const Figure *figure);

#endif
