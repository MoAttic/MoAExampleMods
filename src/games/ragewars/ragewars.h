/* Rage Wars. The game imports its cartridge itself, so this folder offers no converter. It reads the pack of that importer and bakes the
 * light of its levels.
 *
 * scene_index.bin lists the sectors of a level. A sector holds five parts: packed pieces, free pieces, simple instances, light volumes, and
 * for each light volume the list of the pieces that it lights. A record part starts with its record size and its record count. Then follow
 * all first bytes of the records, all second bytes and so on. Words are little endian. The member lists are the one part that the importer
 * copies as the cartridge has it, so those are big endian.
 *
 * The world is y up. A piece is z up, and the game places it with its y and z swapped. */
#ifndef GAMES_RAGEWARS_H
#define GAMES_RAGEWARS_H

#include "core/level.h"
#include "core/light_level.h"

/* The files of the pack of the game, and the digest of each one that was read. */
typedef struct {
    ZipFiles files; /* sorted by name */
    Json *read;
} GamePack;

[[nodiscard]] GamePack game_open(Bytes archive);
[[nodiscard]] Bytes game_file(GamePack *pack, const char *path);

/* A piece of a sector. Its matrix takes object units, z up, to world units. */
typedef struct {
    int object, actor;
    Matrix matrix;
    Vec low, high;
    bool hidden; /* the game never draws it */
} RagePiece;

typedef enum { VOLUME_BALL, VOLUME_BLOCK, VOLUME_CONE } VolumeShape;

typedef struct {
    int shape;
    Matrix into; /* world units to the volume, which spans -1 to 1 */
    Vec low, high;
    double falloff, least; /* least is the share of light that a surface gets which faces away */
    Vec colour, axis;      /* axis is the way that the light of a block shines */
    bool darkens, chosen;  /* a chosen one lights only its members */
    Ints members;          /* the numbers of the pieces of the sector */
} RageVolume;

typedef struct {
    RagePiece *pieces;
    RageVolume *volumes;
    size_t piece_count, volume_count;
} RageSector;

/* The parts of a pack directory: a count, that many offsets, and the end. */
[[nodiscard]] BytesList rage_directory(Bytes data);
/* The sectors of a level from level_info.bin and scene_index.bin. */
[[nodiscard]] RageSector *rage_sectors(Bytes info, Bytes index, size_t *count);
/* A way through a matrix, which does not move it. */
[[nodiscard]] Vec matrix_way(const Matrix *matrix, Vec way);

/* The light that the game gives a vertex of a still piece: its baked colour and the light volumes around it. A result is the byte that the
 * game multiplies a texel with. The game lets some volumes flicker around that value, and the value here is the one it rests on. */
typedef struct {
    const RageVolume *items[64];
    size_t count;
    const Vec *day; /* the way to the sun of a level without volumes, or NULL */
} RageLights;

/* The volumes that touch the box of a piece and light it, in their order. */
[[nodiscard]] RageLights rage_lights(const RageSector *sector, size_t number, const Vec *day);
/* The way to the sun of a level. */
[[nodiscard]] Vec rage_sun(Bytes info);
/* The share of the light of a volume that a vertex gets, below 0 for a volume that darkens. */
[[nodiscard]] double rage_reaches(const RageVolume *volume, Vec place, Vec normal);
/* The colour of a vertex in bytes. baked counts in bytes, and normal is 127 long for a whole one. */
[[nodiscard]] Vec rage_shade(Vec baked, Vec place, Vec normal, const RageLights *lights);

/* A vertex of an object. The game lights one that is lit, and keeps the stored colour of any other one. */
typedef struct {
    Vec place, normal, colour, baked;
    double uv[2];
    bool lit;
} RageVertex;

/* One material of an object, with only the vertices that its triangles use. */
typedef struct {
    RageVertex *vertices;
    size_t vertex_count;
    int (*faces)[3];
    size_t face_count;
    const Json *material;
    bool mirror;
} RagePart;

typedef struct {
    RagePart *parts;
    size_t count;
} RageModel;

/* The parts of one object file of the importer. */
[[nodiscard]] RageModel rage_model(Bytes file);
/* A part that the game lights itself, with the normals that its lamps meet. Each vertex takes the flat normal of its face, and one that faces
 * of several planes share is split. Then the vertices of one place take the sum of the normals that stand less than 60 degrees from their
 * own. The stored normals only serve the light of the cartridge. */
[[nodiscard]] RagePart rage_creased(const RagePart *part);
/* A corner in the world, first put on the grid in the scaled frame of its piece and then on the level. The models miss the grid of the level
 * a little, so two neighbours would leave a gap that light leaks through. The renderer of the game does the same. */
[[nodiscard]] Vec rage_weld(const Matrix *matrix, Vec point);

typedef struct {
    Scene scene;
    LightPieces pieces;
    OldLight *old;
} RageLevel;

/* Every still piece of a level as the game places it, in metres, with the vertex light that the game gives it. */
[[nodiscard]] RageLevel rage_level(GamePack *pack, int number);

/* The baked light of every level that has a profile, as one archive that the game mounts beside its own pack. tell gets one line for each
 * level. */
[[nodiscard]] Bytes ragewars_light(Bytes game, void (*tell)(const char *line));

/* The pack that the game made of one edition of the cartridge, and the bake of it. */
typedef struct {
    Bytes game, light;
} RageBake;

/* The files of core/light_tiles.h that MonkeyWars tracks, with the light profile, for each level: NNNN.tiles, NNNN.air and NNNN.json, as one
 * archive. The first bake is written in full, and any other edition says only what differs. */
[[nodiscard]] Bytes ragewars_light_files(const RageBake *bakes, size_t count, void (*tell)(const char *line));

#endif
