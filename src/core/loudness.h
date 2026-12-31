/* One loudness for every imported sound but music: each kind of cue has its target, so voices, weapons and ambient sounds of
 * all games mix alike. */
#ifndef CORE_LOUDNESS_H
#define CORE_LOUDNESS_H

#include "core/common.h"

typedef enum { LOUD_VOICE, LOUD_WEAPON, LOUD_AMBIENT } Loudness;

/* The kind of a cue by its name. A name that no owner has is refused. */
[[nodiscard]] Loudness loudness_kind(const char *cue);
/* The name of a kind. */
[[nodiscard]] const char *loudness_name(Loudness kind);
/* The samples, in the units of 16 bit sound, at the target of their kind. The target is the RMS of the blocks that are not far
 * below the loudest one, so silence around a sound does not count. The gain stops where the peak meets its ceiling, so nothing
 * clips. Each sample is rounded once, here. */
[[nodiscard]] int16_t *loudness_fit(const double *samples, size_t count, uint32_t rate, Loudness kind);

#endif
