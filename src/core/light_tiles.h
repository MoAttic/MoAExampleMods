/* The tracked form of baked light, motech.light-tiles/1: how bright each texel of each wall is beside the light that the cartridge gave it.
 * It names no game.
 *
 * The reader makes the walls, their order, their size in texels and their old colours from the level of the player. The file states none of
 * them, so it holds no place, size, outline or colour of the cartridge, and without the level its numbers do not even part into walls.
 * A texel that no triangle shows takes whatever costs least, so no outline stands in the numbers either.
 *
 * MTLT, the version 1, the sha256 of the file that tells the build of the level as 64 letters, then as floats the texels for a metre, the
 * exposure, the ceiling, the scale of the light and the step of the waves, the crc32 of the wall sizes, and one probe for the air: six
 * faces of sky and six of bounce. Then the count of the suns and live lamps, each as the length of its name, the name and its channel.
 * Then the size of the coded numbers, and those.
 *
 * The numbers are one stream of adaptive bits. For each wall it holds four planes in blocks of cosines: the brightness, and what red, green
 * and blue miss after it, which is nothing where no live lamp was taken out. After all walls it holds the visibility of the live lamps,
 * without a loss. A stored value is the square root of the light over the scale, times 255. */
#ifndef CORE_LIGHT_TILES_H
#define CORE_LIGHT_TILES_H

#include "core/light_air.h"
#include "core/light_keep.h"

typedef struct {
    const Lit *lit;
    const Layers *layers;
    const OldLight *old;
    const Air *air;
    const int *channels;
    const char *source; /* the sha256 of the file that tells the build of the level */
    double exposure;
    double quality; /* the step of the waves, in steps of 255 of the brightness on screen */
} TilesInput;

/* Only a level that keeps its old colours has all of its still light in one part. */
[[nodiscard]] Bytes light_tiles_file(const TilesInput *input);

#endif
