/* What a straight line crosses: the collision mesh and the drawn mesh of a level. It names no game. */
#ifndef CORE_SIGHT_H
#define CORE_SIGHT_H

#include "core/collision.h"

/* Whether the line from start to end crosses a triangle. */
[[nodiscard]] bool sight_blocked(const Triangles *solid, Vec start, Vec end);
/* Adds the triangles that a level.glb draws, in metres. A node is placed by its matrix only. */
void sight_add_drawn(Triangles *solid, Bytes geometry);

#endif
