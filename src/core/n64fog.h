/* Fog and colour as a Nintendo 64 game hands them to the chip, in the units of a level. */
#ifndef CORE_N64FOG_H
#define CORE_N64FOG_H

#include "core/json.h"

/* The colour at a place of a record. Five bits of each channel are kept. */
[[nodiscard]] Json *fog_colour(Bytes record, size_t at);
/* The fog with the colour at a place, which starts at a depth of the screen from 0 to 1000 and ends at the far plane. near and
 * far are in source units of the given metres. */
[[nodiscard]] Json *fog_of(Bytes record, size_t colour, double start, double near, double far, double metres);

#endif
