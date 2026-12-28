/* The ladders of a level, found in the walls that a fighter climbs. It names no game. */
#ifndef CORE_LADDER_H
#define CORE_LADDER_H

#include "core/collision.h"
#include "core/json.h"
#include "core/navmesh.h"

/* The ladders that a bot can take, each as the floor before its foot and the floor behind its head. The triangles with the surface climb
 * that share a corner are one ladder. A ladder looks where its largest upright face does, or the other way when it has a face there too.
 * One without a floor at both ends is left out, and a player still climbs it. */
[[nodiscard]] Json *ladder_rows(const Triangles *solid, int climb);
/* Adds the ladders of a level as ways of its navmesh. The navmesh file does not hold them, and the game reads them from the level too. */
void ladder_ways(NavMesh *mesh, const Json *level);

#endif
