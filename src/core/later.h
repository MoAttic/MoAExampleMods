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
/* Reads the textures that the batches draw, and adds their rows. */
[[nodiscard]] FigureTexture *later_textures(const Source *source, const Spans *bank, const Batches *batches, size_t *count, Json *rows);

#endif
