/* The overlay kind cues: a catalog that a person wrote names a sound number of the source for each cue of a character or a level.
 * Its rows go into the cue table of the pack. The table also names the owner with its missing cues, so the game can tell a cue
 * without a sound from a forgotten one. A character may also have lines that it says now and then: quip, of a bot before it attacks, and
 * enemy_spot, of any fighter as an enemy comes into view. The member quip of the catalog then says how often, and that goes into the table
 * as it is. */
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

/* A cue of a weapon or a pickup with the sound number that the source plays for it. */
typedef struct {
    const char *cue;
    int64_t number;
    bool near; /* it fades fast and is not heard from afar */
} CueWish;

typedef struct {
    CueWish *items;
    size_t count, room;
} CueWishes;

/* A weapon or the look of a pickup with the cues that a converter found itself. */
typedef struct {
    Json *owner; /* its kind and its id */
    CueWishes wishes;
    const Json *sources;
} CueOwner;

/* Writes the cues of some owners. A cue without a wish, or whose number plays nothing, is missing. */
void cues_add(Pack *pack, const CueOwner *owners, size_t count, CueFinder find);
/* Refuses a cue table that does not name each cue of an owner, either with a sound or once as missing. */
void cues_answered(const Json *table, const char *kind, const char *id);
/* How many owners of a kind a cue table has. */
[[nodiscard]] size_t cues_owners(const Json *table, const char *kind);

#endif
