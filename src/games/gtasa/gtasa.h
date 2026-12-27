/* The disc of the third source, the North American release 1.03: the player character and Big Smoke.
 *
 * The source is a CHD image. Its identity is the SHA-256 of the file and of its unpacked data track. A provenance row names the file of
 * the disc, the entry in it and the byte range. */
#ifndef GAMES_GTASA_H
#define GAMES_GTASA_H

#include "core/cues.h"
#include "core/files.h"
#include "core/skin.h"
#include "disc/disc.h"

/* The files that one fighter is made of, with the provenance row of every part that was read. */
typedef struct {
    Disc *disc;
    Json *rows;
} DiscReader;

[[nodiscard]] Json *disc_row(const char *file, const char *entry, size_t start, Bytes data);
[[nodiscard]] Bytes reader_file(DiscReader *reader, const char *path);
/* An entry of a VER2 archive by its name, whatever the case. */
[[nodiscard]] Bytes reader_entry(DiscReader *reader, const char *path, const char *name);

typedef struct {
    int id;
    int parent; /* the number of a lower bone, -1 for the root */
    double inverse[16]; /* model space to bone space, rows right, up, at and position */
} Bone;

/* A skinned mesh in metres, z up. Each vertex follows the bone with the most weight. */
typedef struct {
    Corner *items; /* the vertices, in model space */
    size_t count, room;
    Faces faces;
    Bone *bones;
    size_t bone_count;
} SkinnedMesh;

/* The clump of a DFF file. A body part of the player has one clump for each build, named by its root bone. build may be NULL. */
[[nodiscard]] SkinnedMesh mesh_read(Bytes data, const char *build);
/* The one texture of a dictionary that is not made for a fat or a muscular build. */
[[nodiscard]] Picture texture_read(Bytes data, const char *name);

/* A key of a track: its time in sixtieths of a second, the rotation and, in the moving form, the place. */
typedef struct {
    int time;
    Place place;
    bool moves;
} TrackKey;

typedef struct {
    int bone;
    TrackKey *keys;
    size_t count;
} BoneTrack;

typedef struct {
    const char *name;
    int number; /* in its package */
    BoneTrack *tracks;
    size_t count;
} Animation;

typedef struct {
    Animation *items;
    size_t count, room;
} Animations;

/* Adds the animations of an ANP3 package. The first of a name is kept. */
void animations_add(Animations *out, Bytes package);
[[nodiscard]] const BoneTrack *animation_track(const Animation *animation, int bone);
/* The rotation and the place of a track at a time in ticks. Before the first key and after the last one they hold. */
[[nodiscard]] Place track_sample(const BoneTrack *track, double time, bool *moves);
/* The count of frames of an animation at the rate of the pack, from the start to the last key. */
[[nodiscard]] size_t animation_frames(const Animation *animation);
/* The ticks of one frame of the pack. */
[[nodiscard]] double frame_ticks(void);

/* A clip of the pack with the animation that it takes. */
typedef struct {
    const char *name;
    const Animation *animation;
} ClipSource;

/* A figure in metres from the parts, each with the number of its texture. All parts share one skeleton. */
[[nodiscard]] Figure gtasa_figure(const char *id, const char *title, const SkinnedMesh *parts, const int *numbers, size_t count,
                                  const FigureTexture *textures, const ClipSource *clips, size_t clip_count);

/* Adds the sound of a number, bank * 1000 + sound, to the pack. */
[[nodiscard]] CueSounds gtasa_cue(Pack *pack, int64_t number);

#endif
