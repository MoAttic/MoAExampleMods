/* The gib sheet of a fighter, data/<pack>/<fighter>/gibs.json: where the game cuts its head, arms and legs from its torso when it bursts,
 * and what the cuts show. The game keeps a fighter without a sheet whole. */
#ifndef CORE_GIBS_H
#define CORE_GIBS_H

#include "core/pack.h"

/* What the cuts of a figure show. Each figure has to name it. */
typedef enum {
    CUTS_UNNAMED, /* refused */
    CUTS_NONE,    /* the figure never comes apart and gets no sheet */
    CUTS_FLESH,   /* flesh round a bone, in the blood colour of the match */
    CUTS_METAL,   /* a machine: bare metal that runs with dark oil */
} Cuts;

/* Lays the five cuts through the thin places of the skin and adds the sheet to the pack. The models are all looks of the fighter, which share
 * the sheet, so each cut has to fit every one of them. They and the rig have to be in the pack. */
void gibs_add(Pack *pack, const char *fighter, const char *const *models, size_t count, Cuts cuts, Json *sources);
/* Refuses a pack with a sheet that does not fit the skin of its fighter. Call it on a pack whose overlays are applied. */
void gibs_check(const Pack *pack);

#endif
