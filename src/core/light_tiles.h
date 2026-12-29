/* The tracked form of a finished bake: monkeywars.light-tiles/1 for the walls and monkeywars.light-air/1 for the light in the air. Both give back every
 * byte of the bake. It names no game.
 *
 * The reader makes the walls and their sizes from the level of the player, so the file states none of them. It holds the colour that the bake
 * gave each texel, which holds the room colours of the cartridge.
 *
 * Two builds of one level, such as two editions of a cartridge, have the same walls in another order. So the walls stand in an order of their
 * own (light_tiles_order), the light of the first build is written in full, and any other build says only what differs from it.
 *
 * NNNN.tiles, little endian: MTLT and the version 1. As doubles the texels for a metre and the ceiling. The rows of the image and the crc32 of
 * the wall sizes. A byte with the count of the suns and live lamps, each as the length of its name, the name and its channel. A byte with the
 * count of the builds, each as the sha256 of the file that tells it, in 64 letters, as doubles the exposure and the scale of the light, and
 * the crc32 of its texels. Then the size of the stream, and the stream.
 *
 * NNNN.air: MTLA and the version 1. A byte with the count of the builds, in the order of the tiles, each as the head of its light-probes.bin
 * from the origin to the scales, and the crc32 of its probes. Then the size of the stream, and the stream. */
#ifndef CORE_LIGHT_TILES_H
#define CORE_LIGHT_TILES_H

#include "core/light_chart.h"

enum {
    TEXEL_BYTES = 7,  /* red, green, blue and four channels of visibility */
    PROBE_BYTES = 37, /* whether it is open, and three colours for six faces of sky and six of bounce */
    AIR_HEAD = 44,    /* origin, steps, counts and two scales */
};

/* The light of one build. */
typedef struct {
    const char *source; /* the sha256 of the file that tells the build of the level */
    double exposure, scale;
    const uint8_t *texels; /* of every wall, in the order of the walls */
    Bytes air;             /* AIR_HEAD bytes and then the probes */
} TilesBuild;

typedef struct {
    const char *name;
    int channel;
} TilesLamp;

typedef struct {
    double density, ceiling;
    size_t height;
    const int (*walls)[2]; /* texels across and down */
    size_t wall_count;
    const TilesLamp *lamps;
    size_t lamp_count;
    const TilesBuild *builds;
    size_t build_count;
} TilesInput;

/* The numbers of the charts in the order of the file: the tallest first, then the widest, then by the box around each in the level and by the
 * way it faces. It is the same for every build that has the same walls. */
[[nodiscard]] size_t *light_tiles_order(const Charts *charts);
[[nodiscard]] Bytes light_tiles_file(const TilesInput *input);
[[nodiscard]] Bytes light_air_file(const TilesInput *input);

#endif
