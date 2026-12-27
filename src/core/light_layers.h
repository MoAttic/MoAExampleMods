/* Bakes the light of a level in parts that stay apart: suns, live lamps, lamps, sky and bounce. It names no game.
 *
 * A style of the game weighs the parts later, so a change of style needs no new bake. A texture that glows counts as a lamp: its own
 * surface shines, and what it gives to others comes back as bounce. The walls of the level hold off every sun, and every lamp that has a
 * shadow. A part that moves holds nothing off, since the bake does not know where it stands.
 *
 * A lamp without a shadow stands for light that comes from the whole room. Rays spread over its ball find the near surfaces, and a
 * surface holds it off the more the nearer it is, and never in full. Every surface counts from both sides, for floors, ramps and walls
 * alike. No height and no direction switches it, so no edge shows that nothing throws.
 *
 * The game lights surfaces itself with the suns and the live lamps, so that a fighter can hold one of them off. For each of them the bake
 * keeps its visibility: the share that the walls let through to a texel. Four of them fit into the channels of one image. */
#ifndef CORE_LIGHT_LAYERS_H
#define CORE_LIGHT_LAYERS_H

#include "core/light_chart.h"
#include "core/light_profile.h"
#include "core/rays.h"

enum { SPREAD = 24, AROUND = 32 }; /* rays to a soft lamp, and ways to look beside a floor */

/* What the bake of one level looks at. */
typedef struct {
    const Scene *scene;
    const LightProfile *profile;
    Charts charts;
    const Tracer *tracer;
    const Vec *directions; /* of the weak light, one for each ray */
    const Vec *glow;       /* of each material */
    bool *thin;            /* whether a face lies in one plane with a face that looks the other way */
    Vec ball[SPREAD];      /* places spread evenly over a ball of radius 1 */
    Vec ring[AROUND];      /* ways all round a place */
} Lit;

[[nodiscard]] Lit lit_open(const Scene *scene, const LightProfile *profile);

/* A light that reaches a place: its share there without walls, with its cosine, and the part that the walls let through. The number
 * counts the suns first and then the lamps. */
typedef struct {
    double share, open;
    size_t light;
} Reach;

typedef struct {
    Reach *items;
    size_t count, room;
} Reaches;

/* The light that a place gets without a bounce. */
typedef struct {
    Vec suns, live, lamps;
} Direct;

/* What the suns and the lamps give to a place. normal may be rounded, and flat is that of the wall itself. Adds each light that reaches the
 * place to the list. */
[[nodiscard]] Direct lit_direct(const Lit *lit, Vec place, Vec normal, Vec flat, Vec glow, Reaches *reached);
/* Whether a place lies in a wall, which mostly shows it the backs of its faces. */
[[nodiscard]] bool lit_inside(const Lit *lit, Vec place);
/* How much a floor place lies under a floating deck, from 0 to 1. The ceiling of a room is no deck, since a deck has air beside it. */
[[nodiscard]] double lit_cover(const Lit *lit, Vec place);

typedef enum { PART_SUNS, PART_LIVE, PART_LAMPS, PART_SKY, PART_BOUNCE, PARTS } LightPart;

/* A sun or a live lamp. */
typedef struct {
    const char *name;
    float *open;    /* for each texel the share that the walls let through */
    unsigned meets; /* a bit for each other one whose reach holds one texel with it, with a wall between or not */
} Named;

/* Linear light, three numbers for each texel. The samples are places of the surface at which the level is measured, and the surface that
 * each stands for. */
typedef struct {
    size_t height, sample_count, named_count;
    double *parts[PARTS];
    size_t *samples;
    double *weights;
    Named named[NAMED];
} Layers;

[[nodiscard]] Layers layers_bake(const Lit *lit);
/* The channel of each sun and live lamp, from 0 to 3. Two whose reach meets never share one: the value of the one would let the other shine
 * through a wall. */
void layers_channels(const Layers *layers, int out[static NAMED]);
/* The exposure of the level and its key to fill ratio. floor is the dark floor of the light before, as a stored value. A level outside the
 * limits of its profile is refused. */
[[nodiscard]] double layers_judge(const Layers *layers, const LightProfile *profile, double floor, double *ratio);

[[nodiscard]] static inline Vec texel_light(const double *image, size_t texel)
{
    return (Vec){{image[3 * texel], image[3 * texel + 1], image[3 * texel + 2]}};
}

#endif
