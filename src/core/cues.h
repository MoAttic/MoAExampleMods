/* The overlay kind cues: a catalog that a person wrote names a sound number of the source for each cue of a character or a level.
 * Its rows go into the cue table of the pack. The table also names the owner with its missing cues, so the game can tell a cue
 * without a sound from a forgotten one. */
#ifndef CORE_CUES_H
#define CORE_CUES_H

#include "core/pack.h"

/* One way to play a cue. */
typedef struct {
    const char *path; /* of a WAV file in the pack */
    bool loops;
    int64_t loop_start, loop_end;
    int cents, swing_base, swing_reach;
} CueSound;

typedef struct {
    CueSound *items;
    size_t count, room;
} CueSounds;

/* Adds the samples of a sound number to the pack and answers what it plays. */
typedef CueSounds (*CueFinder)(Pack *pack, int64_t number);

void cues_apply(Pack *pack, const Overlay *overlay, CueFinder find);

#endif
