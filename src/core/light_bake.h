/* Bakes the light of a still level into one image, with rays, while its pack is built. It names no game.
 *
 * A person decides the lamps, the weak light from all sides and how fine the bake is. How bright the level is, nobody decides: the bake
 * takes it from the light that the cartridge gives the same level.
 *
 * The bake lights every surface with the lamps of the light scene and their soft shadows, then with the light that other surfaces give
 * back, then with a weak light from all sides that corners and gaps hold off. Light adds up as linear light. The image holds the square
 * root of it, the value that a pixel of a texture is multiplied by.
 *
 * The level keeps the mood of its own game: one number scales all light so that the mean brightness of the level, over its area, is the
 * one that the light of the source gives it. A shoulder holds every texel below 1, so no surface ever shows brighter than its texture.
 *
 * lightmap.bin is little endian: the magic MTLU, the version 1, the number of corners, then the image coordinates of each corner, two
 * floats, for each triangle of each instance in the order of the light scene. */
#ifndef CORE_LIGHT_BAKE_H
#define CORE_LIGHT_BAKE_H

#include "core/light_rig.h"

/* Writes the light scene of a level in two files, the light image and its coordinates. rigs is the lights.json of the level: its point
 * lights that cast shadows are the lamps, so the live rig and the bake share their places. */
void light_bake_add(Pack *pack, const LevelFiles *files, const Json *spec, const Json *rigs, Json *sources);

#endif
