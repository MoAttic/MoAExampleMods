/* The light rigs, the fog and the camera tour of one converted level. It names no game.
 *
 * What a person decides stands in an overlay: the live rig and the keys of the camera. The level gives the places. A lamp and a
 * camera key name a source placement by its list, its number and a move in metres, so an authored file holds no place of the
 * source. A lamp without floor below it is refused. So is a tour that flies or looks through the collision or the drawn mesh. */
#ifndef CORE_LIGHT_RIG_H
#define CORE_LIGHT_RIG_H

#include "core/collision.h"
#include "core/pack.h"

/* The files beside the one that an overlay writes. */
typedef struct {
    const char *base; /* the folder of the level */
    const Json *level;
    Bytes collision;
} LevelFiles;
[[nodiscard]] LevelFiles level_files(const Pack *pack, const Overlay *overlay);

/* The place that a seed names, not rounded. The list nav holds the points of the nav graph of the source. */
[[nodiscard]] Vec seed_place(const Json *level, const Json *seed);

/* The light that a cartridge gives a level: the ambient and the one directional light of its authentic rig, the way that this light
 * travels, and the fog and sky. */
typedef struct {
    Json *ambient, *colour;
    Vec travel;
    Json *air;
} LevelLight;

/* Adds lights.json and atmosphere.json: the authentic rig, then the live one with a sun with shadows, a fill, the lamps and one
 * light over each water. Answers the rigs. */
Json *light_rig_add(Pack *pack, const LevelFiles *files, const Json *dynamic, Json *authentic, Json *atmosphere, Json *sources);
/* A rig of one light that shines along a direction, as a cartridge draws a region. */
[[nodiscard]] Json *authentic_rig(Json *ambient, Json *colour, Vec travel);
/* The colour of three bytes from 0 to 1. */
[[nodiscard]] Json *byte_colour(Bytes bytes, size_t at);

/* The seeded overlay that writes camera-tour.json. The camera flies straight from key to key. A key with cut starts a new shot at
 * the seconds of the key before it, and the camera jumps there. */
void camera_tour_apply(Pack *pack, const Overlay *overlay);

#endif
