/* The seeded overlay of a navmesh: source placements by list and number become spawns.json and waypoints.json. The overlay holds
 * numbers and moves, never an extracted coordinate. */
#ifndef CORE_SEEDS_H
#define CORE_SEEDS_H

#include "core/collision.h"
#include "core/navmesh.h"
#include "core/pack.h"

/* The two files of a level. */
typedef struct {
    Json *spawns, *waypoints;
} SeededLevel;

/* schemas/nav-settings.json: the size of a fighter and of a step that the navmeshes are baked for. */
[[nodiscard]] const Json *nav_settings(void);
[[nodiscard]] const Json *seeds_read(Bytes data);
/* Makes both files. Every seed that fails is refused, and nothing is dropped. */
[[nodiscard]] SeededLevel seeds_place(const Json *level, const NavMesh *mesh, const Soup *collision, const Json *seeds);
/* The kill boxes of the kill seeds alone, as spawns.json holds them. */
[[nodiscard]] Json *seeds_kill_boxes(const Json *level, const Soup *soup, const Json *seeds);
/* The faces of a collision mesh that join the floor face under a place by shared vertices, one byte for each. only marks the
 * faces that count, or is NULL for all. */
[[nodiscard]] uint8_t *soup_island(const Soup *soup, const uint8_t *only, Vec place);
/* Whether a face looks up and is no steeper than a slope in degrees. */
[[nodiscard]] bool is_floor(const Vec corner[static 3], double slope);

/* Writes spawns.json, and waypoints.json beside it. */
void seeds_apply(Pack *pack, const Overlay *overlay);

/* Adds all ways of a level that its navmesh file does not hold: the ladders, the pads and which lifts go one way. */
void level_ways(NavMesh *mesh, const Json *level);

/* Makes the links of every lift that leaves its place of rest only under a rider go one way. The navmesh file says both ways for all lifts,
 * since the game takes the way from the level too and refuses a file with any other one way link than a drop. */
void lift_ways(NavMesh *mesh, const Json *level);

#endif
