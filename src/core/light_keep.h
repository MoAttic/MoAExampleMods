/* Gives baked light the colours of the light that a level had before. It names no game.
 *
 * Lamps alone can not bring back colours that were painted corner by corner. So the rays give the shape and the shadows, and the old light
 * gives the colour of each texel and the range in which its brightness may stand. A shadow stays a shadow, and no wall turns grey, black or
 * bright by accident. The game draws the suns and the live lamps itself, so they keep their light and the baked rest is what lacks to the
 * whole. */
#ifndef CORE_LIGHT_KEEP_H
#define CORE_LIGHT_KEEP_H

#include "core/light_layers.h"

/* The old light of a face at its corners, as stored values. */
typedef struct {
    Vec corner[3];
} OldLight;

/* Puts the whole light into the lamps, and leaves the sky and the bounce empty. far names the pictures of what lies round the level, such as
 * stars. They keep their old light and do not count as a wall. */
void light_keep(const Lit *lit, Layers *layers, const OldLight *old, double exposure, const char *const *far, size_t far_count);

/* A ratio of two stored brightnesses, bent into its range. Near 1 it hardly moves. */
[[nodiscard]] double keep_held(double ratio, double least, double most);
/* How dark a place may get against the old light, by what it showed there with its paint. A place that looked dark already keeps more of
 * what it had. */
[[nodiscard]] double keep_depth(double old, const Keeping *keeping);

/* A place, the side that it looks to, its surface, and what it shows now and showed in the old light. */
typedef struct {
    Vec at;
    int side;
    double weight, now, was;
} RoomPlace;

/* The old and the new brightness round the corners of a grid. Each side has corners of its own: a lamp hangs near a ceiling and hardly
 * lights it, and the bright floor below must not hide that. */
typedef struct {
    double step, least; /* metres over which a room is measured, and how much of its old brightness it shows at least */
    long low[3], count[3];
    double (*sums)[2];
} Rooms;

[[nodiscard]] Rooms rooms_measure(const RoomPlace *places, size_t count, double step, double least);
/* How much brighter a place must be, so that the room round it shows its share of the old light. A room that has its share is left as it
 * is, which is 1. */
[[nodiscard]] double rooms_gain(const Rooms *rooms, Vec at, int side);

/* For each texel of a face that looks down, and has a face that looks up in the same place, the texel there, or SIZE_MAX. Water and lava are
 * such sheets. Light falls on the upper side, and the eye may be shown either. */
[[nodiscard]] size_t *keep_sheets(const Charts *charts);

#endif
