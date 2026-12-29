/* The first game, the cartridge NTUP revision 1: the fighters and their weapons.
 *
 * All of it holds for Turok 1 only: the root offset, the slot numbers and the layout of an object and of a clip. A later game has to
 * measure its own. */
#ifndef GAMES_TUROK1_H
#define GAMES_TUROK1_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/n64gfx.h"

extern const Layout TUROK1;
/* Metres of a source unit of the world. The player of this game, actor 549, has a collision radius of 20.48 units and is drawn 89 units
 * tall (object 482 at the scale 0.2). A fighter of Rage Wars has a radius of 40.96 units and stands 184.32, at 0.02 m a unit. So a length
 * of this game grows by the two radii. */
static const double TUROK1_METRES = 0.04;

/* Turok, the Campaigner, the Longhunter and the soldier, in the order of the menu. */
enum { TUROK1_FIGHTERS = 4 };
void turok1_fighters(Pack *pack, Fighter out[static TUROK1_FIGHTERS]);
/* What the reader knows of one fighter. */
typedef struct Role Role;
/* The batches of the nodes of an object with joints, and the parent of each node. The caller sets every parent to -1 first. A role
 * leaves out the batches that its fighter does not wear, and NULL keeps them all. */
[[nodiscard]] Batches turok1_nodes(const Role *role, const BytesList *nodes, int *parents, Ints *used);
/* The frames of one packed clip, with a place for each node that has one at rest. A later node is an anchor of an effect. */
[[nodiscard]] Poses turok1_clip(Bytes packed);
void turok1_weapons(Pack *pack, CueFinder find);

#endif
