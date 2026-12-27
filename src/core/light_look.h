/* How baked light shows: its dark floor, its ceiling and its share of key light. It names no game and no level.
 *
 * Light is linear. The game decodes a texel from sRGB, multiplies it with the light, scales that by the exposure of the level, bends it
 * under the ceiling and encodes it to sRGB again. The bend changes nothing up to six tenths of the ceiling. So the dark floor shows
 * exactly as asked, and bright light nears the ceiling and never passes it. */
#ifndef CORE_LIGHT_LOOK_H
#define CORE_LIGHT_LOOK_H

#include "core/space.h"

[[nodiscard]] double look_luma(Vec light);
/* The linear light of a stored sRGB value, and the stored value of a linear light. */
[[nodiscard]] double look_decoded(double stored);
[[nodiscard]] double look_encoded(double light);
/* The light under which a wall shows what the old game showed. That game multiplied the stored value of the texture with the stored colour
 * of the vertex, and the new one multiplies linear light. The two differ in dark channels, where the sRGB curve is straight. paint is the
 * linear colour of the texture. The result lies between the linear and the stored value of the vertex. */
[[nodiscard]] double look_brings_back(double vertex, double paint);
/* Bright light under the ceiling, with its hue kept. */
[[nodiscard]] Vec look_bend(Vec light, double ceiling);
/* What a white texel shows in a light, as stored values. The ceiling is linear. */
[[nodiscard]] Vec look_shown(Vec light, double exposure, double ceiling);

/* A value and the surface that it stands for. */
typedef struct {
    double value, weight;
} Weighed;
/* The value that the darkest percent of the surface stays at or below. It puts the rows in order. */
[[nodiscard]] double look_floor_of(Weighed *rows, size_t count, double percentile);
/* The exposure at which the dark floor of some brightnesses shows as a stored value. */
[[nodiscard]] double look_expose(Weighed *rows, size_t count, double percentile, double target, double ceiling);
/* The light of suns and lamps over the light of sky and bounce, as means over the surface that suns and lamps reach. */
[[nodiscard]] double look_key_to_fill(const Vec *key, const Vec *fill, const double *weights, size_t count);
/* The share of a spot lamp that leaves it, for the cosine to the middle of its beam. The cones are cosines too. */
[[nodiscard]] double look_beam(double cosine, double inner, double outer);
/* The share of the weak light from all sides that a place gets, for how open it is. */
[[nodiscard]] static inline double look_sky(double open, double contact) { return 1 - contact * (1 - open); }

#endif
