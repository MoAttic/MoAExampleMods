/* Nintendo 64 vertices, textures, triangle words and compressed animation tracks. All numbers are big endian.
 *
 * Two batch layouts exist. In the first one a batch owns its vertices and one 16 bit word for each triangle. In the later one a
 * mesh owns one vertex block and a batch is a run of commands that load it into a ring of 32 slots. */
#ifndef CORE_N64GFX_H
#define CORE_N64GFX_H

#include "core/sets.h"
#include "core/space.h"

typedef struct {
    int position[3], st[2], normal[3]; /* normal is also the colour of a vertex that holds one */
    unsigned flags;                    /* byte 7, whose bits only its game knows */
    int added[3];                      /* a colour that its game adds to its light, maybe below 0. 0 unless the game reads one */
} N64Vertex;

typedef struct {
    N64Vertex *items;
    size_t count;
} N64Vertices;

typedef struct {
    int corner[3];
} Face;

typedef struct {
    Face *items;
    size_t count, room;
} Faces;

typedef struct {
    int joint;
    Vec position; /* whole numbers as stored, any number once a rest pose moved them */
    Vec normal;
    double uv[2]; /* texels */
    unsigned flags;    /* of its vertex */
    uint8_t stored[3]; /* the bytes of the normal of its vertex, unsigned */
    int added[3];      /* of its vertex */
    size_t vertex;     /* the number of its vertex in the block */
    bool loose;        /* hangs from its joint, as a braid does from a head, and does not count for the size of that part */
} Corner;

/* The colour of white, then of black, each as red, green, blue and alpha in one word. */
typedef struct {
    uint32_t light, dark;
} Tint;

/* A texture, and the tints of a grey one. */
typedef struct {
    int texture; /* or -1 */
    bool tinted;
    Tint tint;
} Skin;

/* paint is the colour of each corner, by which the light of the level is multiplied. 1 leaves it as it is, and more than 1 is brighter. */
typedef struct {
    Skin skin;
    uint8_t colour[4];
    bool mirror;       /* the texture is half of the picture and repeats mirrored along s */
    bool double_sided; /* its faces show from both sides */
    bool blend;        /* the chip mixes it with what stands behind it */
    Corner *corners;
    size_t corner_count;
    const Vec *paint; /* or NULL */
    Faces faces;
} Batch;

typedef struct {
    Batch *items;
    size_t count, room;
} Batches;

enum { NO_TEXTURE = -1, FLAG_DOUBLE = 0x4, FLAG_BLEND = 0x400, FLAG_MIRROR = 0x800 };

[[nodiscard]] bool same_skin(Skin a, Skin b);
/* The order of skins: the texture number, then the tints, where none stands before any. */
[[nodiscard]] int skin_order(Skin a, Skin b);

/* A block of 16 byte vertices: stride, count, then plain rows or one plane for each byte of the row. */
[[nodiscard]] N64Vertices n64_vertices(Bytes block, bool planes);
/* The faces of a batch of the first layout. The slots hold the first 32 vertices. A word with bit 15 closes a group, and the
 * next 16 vertices then replace the oldest slots. A word of one repeated slot draws nothing. */
[[nodiscard]] Faces n64_ring_faces(const uint16_t *words, size_t word_count, size_t count);
/* Texel coordinates of a vertex: s and t over 32, times the two halves of the scale word over 65536. */
void n64_texels(const int st[static 2], uint32_t scale, double out[static 2]);
/* The batches of one mesh of the later layout. Each of the commands is a set of a 24 byte header and a body. grey holds the
 * numbers of the grey textures. A batch with one of them has its light tint in the colour word and its dark one in the next. */
[[nodiscard]] Batches n64_batches(const N64Vertices *block, const BytesList *commands, size_t flag_word, size_t colour_word,
                                  const Ints *grey);

typedef struct {
    size_t width, height;
    uint8_t **frames; /* RGBA, rows from the top */
    size_t count;
    unsigned ticks; /* game frames that each picture shows while a draw runs through them, thirty in a second */
} Texture;

/* Whether a set of the texture bank holds a grey picture, which only shows in the tints of a batch. */
[[nodiscard]] bool n64_is_grey(Bytes member);
/* One set of the texture bank: header, frames, palettes. A grey picture needs tints, and no other takes them. */
[[nodiscard]] Texture n64_texture(Bytes member, const Tint *tint);
/* The same for the scenery of a level, where a palette belongs to the frame of its number. A set with one palette shares it, and one
 * frame with several palettes is one picture for each. The pictures alone do not say whether they move: a placement shows one of them
 * for good or runs through all. */
[[nodiscard]] Texture n64_paired_texture(Bytes member, const Tint *tint);
/* Every frame and every palette of a set, as the set stores them. It asks for no time and no matching counts. */
[[nodiscard]] Texture n64_stored_texture(Bytes member, const Tint *tint);
/* What the variation byte of an actor asks its scenery to show: the number of one picture, or RUNS_THROUGH for all of them in turn. */
enum { RUNS_THROUGH = -1 };
[[nodiscard]] int n64_variation(Bytes actor, size_t at);
void n64_rgba(unsigned word, uint8_t out[static 4]);
/* A pair of grey and alpha in two tints: white takes the first one and black the second. */
void n64_tinted(unsigned pair, Tint tint, uint8_t out[static 4]);
/* Whether a picture holds a pixel that is fully clear. */
[[nodiscard]] bool has_holes(const uint8_t *rgba, size_t pixels);

/* One row for each joint: the offset from the parent as floats and the rotation as signed 16 bit x, y, z, w. */
[[nodiscard]] Place *n64_rest(Bytes block, size_t *count);

/* Numbers of tracks: track, frame, channel. */
typedef struct {
    double *values;
    size_t count, frames, channels;
} N64Tracks;

/* Each frame of a clip. pairs names the position and rotation track of each joint, and 0xffff keeps the rest value. */
[[nodiscard]] Poses n64_poses(Bytes pairs, Bytes rest, size_t frames, const N64Tracks *positions, const N64Tracks *rotations);
/* Later layout: the position and rotation tracks of one set of header, positions and rotations. Answers the frames. */
[[nodiscard]] size_t n64_cubic_tracks(Bytes streams, N64Tracks *positions, N64Tracks *rotations);

/* Reads numbers low bit first. */
typedef struct {
    Bytes data;
    size_t at; /* in bits */
} Bits;
[[nodiscard]] uint32_t bits_take(Bits *bits, unsigned width);

#endif
