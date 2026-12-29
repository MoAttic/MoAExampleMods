/* The clip-patch overlay: the timing, the weapon hold and authored clips, on the clips.bin of a figure.
 *
 * timing comes first and gives a converted clip a new length. The frames of a source are written one for one at CLIP_RATE, which
 * plays too fast when the source meant fewer a second. trim names the first and the last source frame that stay. speed is how many
 * of those pass in one frame of the clip, so 0.5 lasts twice as long. The frames between come from a smooth curve through the
 * source poses, which a clip that loops also follows from its last pose to its first. close adds that many frames that ease from
 * the last pose back to the first, for a clip whose ends lie apart. All that follows counts frames of the timed clip.
 *
 * hold sets both arms of every converted clip to carry a weapon, except in the clips that keep names. See core/hold.h.
 *
 * The game takes the rest pose of a figure from frame 0 of idle_breath, and binds its model to it. So the model moves into the held
 * pose too, and every tag of the rig takes the axes of the model there. The game turns the head by the facing of its tag, so a tag
 * that kept the axes of the source pose would turn it off the line of fire. The joints of the rig stay: they hold how the figure
 * stands straight, from which the game counts how far each joint bends.
 *
 * Each adjust adds its keys to a clip the figure has, before the hold.
 *
 * Then each authored clip repeats the frames of the clip over, backwards when backward is set, and adds its keys. With still set it
 * repeats only the first of them, so a clip that plays once ends where it began. It is made over the held clip, so it carries the
 * weapon too. An overlay holds only keys that a person wrote. A key is [frame, x, y, z]: degrees about the axes of the model, where
 * y is up, the figure faces +z and +x is its left. The turns apply about x, then y, then z, and are linear between keys. They bend
 * a joint and all that hangs on it, so one overlay fits rigs whose own joint axes differ. plant names joints that keep their lowest
 * height, so a bent leg sinks the body instead of lifting the feet.
 *
 * At last every clip that steps over the ground starts at the same part of its stride. The game plays them in one stride, so a
 * fighter that turns from a run to a side step does not change its feet. */
#ifndef CORE_CLIP_PATCH_H
#define CORE_CLIP_PATCH_H

#include "core/pack.h"

void clip_patch_apply(Pack *pack, const Overlay *overlay);

#endif
