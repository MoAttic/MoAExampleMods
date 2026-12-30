/* Bakes the navmesh of an arena on the machine of the author. The installer only reads the result. */
#ifndef BAKE_BAKE_H
#define BAKE_BAKE_H

#include "core/collision.h"
#include "core/json.h"
#include "core/navmesh.h"

/* All lengths are metres, and the slope is in degrees. The game stops the middle of a fighter at his reach from a wall and holds him up to
 * that far past a ledge. The radius is his size against kill boxes. The navmesh keeps ledge from ledges. */
typedef struct {
    double cell, cell_height, radius, reach, ledge, height, climb, slope, jump, drop, swim_depth;
} BakeSettings;

typedef struct {
    NavLink *items;
    size_t count, room;
} NavLinks;

/* Each triangle with its area as its surface: 0 wall, 1 walk, 2 swim. Every wet triangle gets the water surface over its part below the
 * swim line, so a wall under water leaves no slot in it. Floor there becomes bed that nobody walks, and a wall stays whole. The swim depth
 * is under the climb, so shallow floor and water surface join by themselves. only marks the faces that count, or is NULL for all. */
[[nodiscard]] Triangles bake_areas(const Soup *soup, const uint8_t *only, const Json *surfaces, const BakeSettings *settings);
/* The triangles of one area, or with 0 the walls. */
[[nodiscard]] Triangles bake_walls(const Triangles *areas);
/* Shore links between open edges of water and floor, jumps and drops between separate floors, and dives between separate water surfaces,
 * of different height or parted by something that hangs down to the water. The body of a fighter has room on the whole way of a link. */
[[nodiscard]] NavLinks bake_links(const NavMesh *mesh, const Triangles *areas, const BakeSettings *settings);
/* Whether a swimmer gets under water from one surface to a higher one: the opening from the higher of the two floors to the lower surface
 * takes the body, and nothing crosses the line through its middle. */
[[nodiscard]] bool bake_dive_opens(Vec high, Vec low, const Triangles *walls, double body);

/* The links without the drops whose way touches a kill box: a bot would jump to its death. */
[[nodiscard]] NavLinks bake_safe_links(const NavLinks *links, const Json *kill, const BakeSettings *settings);
/* Refuses an arena with a place that a fighter falls to and never leaves, unless a kill box covers it, or with a kill box that touches a
 * normal place. areas is the whole collision with its areas. Answers how many landings lie in kill boxes. */
[[nodiscard]] size_t bake_check_falls(const NavMesh *mesh, const Triangles *areas, const Json *spawns, const Json *waypoints,
                                      const BakeSettings *settings);

#endif
