/* What a finished pack holds of an arena, as the port witness of `cakeunbake parity`. It reads the files the game reads and names no game. */
#ifndef PARITY_FACTS_H
#define PARITY_FACTS_H

#include "core/light_scene.h"
#include "core/zip.h"

/* The files of a rompack as a pack to read from. */
[[nodiscard]] Pack facts_pack(const ZipFiles *files);
/* The color of white under the authentic rig of an arena, 0 to 255, by the one formula of the game: ambient and the first directional
 * light. */
[[nodiscard]] Vec facts_lit(Vec normal, const Json *rig);
/* The facts of an arena in the form cakeunbake.witness/1: lift.travel, lift.seconds, lift.rest and lift.leaves by instance, start by its
 * place in the list, texture by number and light by scenery object. base is the folder of the arena in the pack. */
[[nodiscard]] Json *facts_of(const Pack *pack, const char *base);

#endif
