/* Bakes the light of one level into the files of the form motech.baked-light/1, which the game reads. It names no game.
 *
 * The profile of the level gives its lights and how it shall look. The dark floor of the level is measured in the light that it had before,
 * and the exposure is the one at which the bake shows that floor as bright as the profile asks.
 *
 * light_profile.json: the profile as the game reads it. baked_light.json names it and every file that the bake read by their digests, so a
 * bake of another build of the level is never shown.
 *
 * Four images: lamps, sky, bounce and the visibility of the suns and live lamps. The first three hold the square root of linear light over
 * the scale of the image.
 *
 * baked_light.bin: MTBL, the version 1, the counts of pieces and corners, for each piece its sector, prop, object, variant, first corner and
 * corners, then two image coordinates for each corner. A corner is named by its piece and its place in the index list of the model that the
 * piece draws, so the game needs no new model file.
 *
 * light_probes.bin: MTLP, the version 1, the origin and the steps of the grid, its counts and the scales of sky and bounce, then for each
 * probe a byte that says whether it is valid, and three bytes for each of its six faces, first of the sky and then of the bounce. */
#ifndef CORE_LIGHT_LEVEL_H
#define CORE_LIGHT_LEVEL_H

#include "core/light_keep.h"
#include "core/zip.h"

enum : uint32_t { WHOLE_LEVEL = UINT32_MAX }; /* the sector of a piece that is a node of level.glb */

/* One drawn piece, in the order of the faces of the scene. */
typedef struct {
    uint32_t sector, prop, object, variant;
    size_t corners;
    bool turned; /* its faces run the other way in the scene */
} LightPiece;

typedef struct {
    LightPiece *items;
    size_t count, room;
} LightPieces;

typedef struct {
    const char *built;          /* the one source that tells the build of the level. With it the bake is written as light_tiles.h says */
    const char *name;           /* as its profile gives it, such as pack:level */
    const char *base, *texture; /* the paths of its files and of its images, without their last part */
    const Json *profile, *level; /* level is level.json, or NULL for a level that the game imports itself */
    Scene scene;
    LightPieces pieces;
    const OldLight *old;     /* of each face */
    const Json *sources;     /* the digest of each file that was read, by its path */
    const char *const *far;  /* the pictures of what lies round the level */
    size_t far_count;
} LightLevel;

typedef struct {
    size_t width, height, probes, valid_probes;
    double key_to_fill, floor, exposure;
} LightReport;

[[nodiscard]] ZipFiles light_level_bake(const LightLevel *level, LightReport *report);
/* How bright the darkest percent of the surface shows by the old light, as a stored value. */
[[nodiscard]] double light_level_floor(const Scene *scene, const OldLight *old, double percentile);
/* The seeded overlay that writes light_profile.json and the bake of a level of the pack. The old light is the authentic rig of its
 * lights.json. */
void light_level_apply(Pack *pack, const Overlay *overlay);

#endif
