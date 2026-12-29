/* Bakes the navmesh of an arena on the machine of the author. The installer only reads the result. */
#ifndef BAKE_BAKE_H
#define BAKE_BAKE_H

#include "core/collision.h"
#include "core/json.h"
#include "core/navmesh.h"

/* All lengths are metres, and the slope is in degrees. The game stops the middle of a fighter at his reach from a wall and holds him up to
 * that far past a ledge. The radius is his size against decks. The navmesh keeps ledge from ledges. */
typedef struct {
    double cell, cell_height, radius, reach, ledge, height, climb, slope, jump, drop, swim_depth;
} BakeSettings;

typedef struct {
    NavLink *items;
    size_t count, room;
} NavLinks;

/* A lift of the level: its two stops, and its deck where it rests, which is the first. One that is ridden leaves that stop only under a
 * rider. */
typedef struct {
    Vec stops[2];
    Triangles deck;
    bool ridden;
} BakeLift;

/* Each triangle with its area as its surface: 0 wall, 1 walk, 2 swim. Every wet triangle gets the water surface over its part below the
 * swim line, so a wall under water leaves no slot in it. Floor there becomes bed that nobody walks, and a wall stays whole. The swim depth
 * is under the climb, so shallow floor and water surface join by themselves. only marks the faces that count, or is NULL for all. */
[[nodiscard]] Triangles bake_areas(const Soup *soup, const uint8_t *only, const Json *surfaces, const BakeSettings *settings);
/* The triangles of one area, or with 0 the walls. */
[[nodiscard]] Triangles bake_walls(const Triangles *areas);
/* Shore links between open edges of water and floor, jumps and drops between separate floors, and dives between separate water surfaces,
 * of different height or parted by something that hangs down to the water. The body of a fighter has room on the whole way of a link. */
[[nodiscard]] NavLinks bake_links(const NavMesh *mesh, const Triangles *areas, const BakeSettings *settings);
/* The way of the deck of a lift seen from above and four fifths of a radius around it, a convex outline. A fighter who waits in it stands
 * under the deck, which then halts over him. One who only crosses it is gone before that. The game lets a deck pass at half a radius. */
enum { COLUMN_CORNERS = 32 };
typedef struct {
    Vec corner[COLUMN_CORNERS]; /* at height 0 */
    size_t count;
} LiftColumn;
[[nodiscard]] LiftColumn bake_lift_column(const BakeLift *lift, const BakeSettings *settings);
/* The links of a lift, between every separate floor beside its deck at one stop and every one at the other. A stop is the middle of the
 * deck, and each end is the nearest place of that floor outside of its column at the height of that stop.
 * It starts at the place of rest. A ridden lift never comes to who waits at its other stop, so its links go one way. */
[[nodiscard]] NavLinks bake_lift_links(const NavMesh *mesh, const BakeLift *lift, const Triangles *walls, const BakeSettings *settings);

/* Whether a swimmer gets under water from one surface to a higher one: the opening from the higher of the two floors to the lower surface
 * takes the body, and nothing crosses the line through its middle. */
[[nodiscard]] bool bake_dive_opens(Vec high, Vec low, const Triangles *walls, double body);

/* Whether a drop or jump ends in the way of a lift deck. With the deck up a bot lands on it and stands there, and a lift that waits until
 * it is empty never goes down again. */
[[nodiscard]] bool bake_in_shaft(const NavLink *link, const BakeLift *lifts, size_t lift_count, const BakeSettings *settings);
/* Those of the links into lift shafts that lead where no way of the mesh does. The mesh holds all other links. */
[[nodiscard]] NavLinks bake_needed_links(const NavMesh *mesh, const NavLinks *shaft);

/* Drops from the floors that a pad leads to, over an open edge to the floor below. bake_links joins open edges alone, and a floor that goes on under
 * a balcony has none there. The mesh holds the pads as ways. */
[[nodiscard]] NavLinks bake_perch_drops(const NavMesh *mesh, const Triangles *areas, const BakeSettings *settings);

/* The links without the drops whose way touches a kill box: a bot would jump to its death. */
[[nodiscard]] NavLinks bake_safe_links(const NavLinks *links, const Json *kill, const BakeSettings *settings);
/* Refuses an arena with a place that a fighter falls to and never leaves, unless a kill box covers it, with a pad that leads to such a
 * place, or with a kill box that touches a normal place. areas is the whole collision with its areas. Answers how many landings lie in kill boxes. */
[[nodiscard]] size_t bake_check_falls(const NavMesh *mesh, const Triangles *areas, const BakeLift *lifts, size_t lift_count,
                                      const Json *spawns, const Json *waypoints, const BakeSettings *settings);

#endif
