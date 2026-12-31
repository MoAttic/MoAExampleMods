/* The import audit: a finished pack against the figures and the rules of the game that it came from.
 *
 * Every pack is audited as it is made, and one that fails is refused. The measures are the same for all games. What a game shows stands in
 * its AuditRules, so a new game brings rules and no code.
 *
 * - Bones: the upper arms and the forearms keep the length that the source gives them.
 * - Reach: how far a wrist lies from its shoulder, as a share of the arm. An arm that is folded shows a hand beside its elbow and looks
 *   tiny although its bones are right. No clip may fold an arm far below what the source shows, in its idle clip or in the same clip.
 * - Elbow: the way that an elbow points in the idle clip, against the source.
 * - Clips: a clip that the source has keeps its number, so no fighter plays the motion of another name. A clip that a person made over one of
 *   the source is measured against that one.
 * - Moves: a fighter of a finished pack brings every clip of CLIP_NAMES, for the game puts none in the place of another.
 * - Weapons: the longest side of a held weapon is that of a thing in a hand. The cartridges draw theirs from 0.4 to 1.4 m.
 * - Pickups: each one turns as its game turns it and never rises, has a sound as it is taken, and has one as it comes back where the game
 *   has one. A weapon has a sound as it is taken. */
#ifndef CORE_AUDIT_H
#define CORE_AUDIT_H

#include "core/pack.h"
#include "core/space.h"

/* How the pickups of a game behave in its story or in its matches. */
typedef struct {
    double spin;    /* degrees in a second */
    bool comes_back; /* with a sound */
} AuditMotion;

struct AuditRules {
    double reach; /* the least share of the reach of the source */
    double elbow; /* the most degrees that an elbow points away from the source, or 0 for a game whose idle clips point no weapon ahead */
    AuditMotion story, match;
    const char *turning; /* the start of the ids that turn in the story too, or NULL */
};

typedef struct {
    const char *name;
    int64_t source; /* the number of the clip */
    double reach[2]; /* the least of the right and of the left arm */
} AuditClip;

typedef struct {
    const char *id;
    double bones[2][2]; /* the upper arm and the forearm of the right and of the left side, in metres */
    double reach[2];    /* in the first frame of the idle clip */
    Vec elbows[2];      /* the way they point there, of length 1 */
    AuditClip *clips;
    size_t clip_count;
} AuditFigure;

typedef struct {
    AuditFigure *items;
    size_t count, room;
} AuditFigures;

/* The figures of a pack as they stand in it now. */
[[nodiscard]] AuditFigures audit_figures(const Pack *pack);
/* Refuses a finished pack that breaks the rules. source holds its figures as they were before any overlay. */
void audit_check(const Pack *pack, const AuditFigures *source, const AuditRules *rules);
/* Refuses a finished pack with a fighter that lacks a clip of CLIP_NAMES. */
void audit_moves(const Pack *pack);
/* The same measures as a document, for people: each fighter with its source beside it. */
[[nodiscard]] Json *audit_report(const Pack *pack, const AuditFigures *source);

#endif
