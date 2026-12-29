/* The light profile of a level, motech.light-profile/1: its lights, how fine the bake is and the look that the level opens with.
 *
 * A lamp stands at an entry of a list of level.json and a move in metres, so no place of the source is tracked. A level that the game
 * imports itself has no such lists, and its lamps stand from the origin of the level. */
#ifndef CORE_LIGHT_PROFILE_H
#define CORE_LIGHT_PROFILE_H

#include "core/json.h"
#include "core/space.h"

enum { SUNS = 2, LAMPS = 64, LIVE = 8, GLOWS = 32, NAMED = SUNS + LIVE }; /* the most of each in one level */

typedef struct {
    const char *name;
    Vec colour, direction; /* the colour times the intensity, and the way that the light travels */
    double angle;          /* degrees across */
} Sun;

/* A small ball that shines. The game lights walls and fighters with a live one itself. A lamp without a shadow stands for light that comes
 * from the whole room. */
typedef struct {
    const char *name;
    Vec at, colour;
    double intensity, radius, range;
    bool shadow, live, spot;
    Vec direction;
    double inner, outer; /* the cones of a spot, as cosines */
} Lamp;

/* A texture that shines. */
typedef struct {
    const char *texture;
    Vec colour;
} Glow;

/* How far the bake may leave the light that the level had before, as shares of its stored brightness: the least of a bright place, the
 * least of one that was dark, the most, and the mean of the level. */
typedef struct {
    double least, dark, most, mean;
} Keeping;

/* A surface that faces up gets the sky, one that faces down the ground, and a wall half of each. */
typedef struct {
    Sun suns[SUNS];
    Lamp lamps[LAMPS];
    Glow glows[GLOWS];
    size_t sun_count, lamp_count, glow_count;
    Vec sky, ground;
    double reach, contact;           /* metres within which a surface holds the weak light off, and how much of it */
    double density;                  /* texels for each metre */
    size_t rays, bounces;
    double percentile, match;        /* the share of the surface that is the dark floor, and its brightness beside the old one */
    double ceiling;                  /* linear, the most that a surface shows */
    double least_ratio, most_ratio;  /* the span of key to fill */
    bool keeps;                      /* whether the level keeps its old colours */
    Keeping keeping;
} LightProfile;

/* The checked profile of the level with that name. level is its level.json, or NULL for a level that the game imports itself. */
[[nodiscard]] LightProfile light_profile_read(const Json *value, const char *name, const Json *level);
/* The profile as the game reads it, without the rule for the old colours, which is for the bake alone. */
[[nodiscard]] Bytes light_profile_write(const Json *value);

#endif
