/* A figure of a pack, read back from the files that figure_write made. */
#ifndef CORE_FIGURE_READ_H
#define CORE_FIGURE_READ_H

#include "core/hold.h"

/* The joints with the pose that the model is bound in. The rig does not hold that pose: it holds how the figure stands straight. */
[[nodiscard]] Bones figure_bones(const Json *rig, Bytes model);
/* The frames of a clip from the bytes of clips.bin and its row in clips.json. */
[[nodiscard]] Poses figure_frames(Bytes body, const Json *row, size_t joints);

#endif
