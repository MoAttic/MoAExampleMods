/* What the figures and sounds of the two later Turok games share. */
#ifndef CORE_LATER_H
#define CORE_LATER_H

#include "core/figures/figures.h"
#include "core/n64audio.h"
#include "core/skin.h"

typedef struct {
    const char *name;
    int number; /* of the source clip */
} ClipRow;

/* Reads one move: the track numbers in part 1, the rest places in part 2 and the cubic tracks in part 5. */
[[nodiscard]] FigureMove later_move(Bytes packed);
/* Reads the clips of an object: the track numbers in part 1, the rest places in part 2 and the cubic tracks in part 5. */
[[nodiscard]] FigureClip *later_clips(Bytes animations, const ClipRow *rows, size_t count);
/* The numbers of the motions that an object shows, one for each of its clips. parts are those of the object. */
[[nodiscard]] Ints later_motions(const BytesList *parts);
/* How many moves of a figure another object shows too. A clip is the same move in both where it has the same motion number. */
[[nodiscard]] size_t later_moves(const Ints *figure, const Ints *other, const ClipRow *rows, size_t count);
/* Reads the textures that the batches draw, and adds their rows. */
[[nodiscard]] FigureTexture *later_textures(const Source *source, const Spans *bank, const Batches *batches, size_t *count, Json *rows);

#endif
