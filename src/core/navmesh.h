/* navmesh.bin: a header, the Detour tile after it, snapping and reach.
 *
 * Little endian:
 *
 * | at  | type     | holds                                                                                         |
 * |-----|----------|-----------------------------------------------------------------------------------------------|
 * | 0   | 4 bytes  | MTNV                                                                                          |
 * | 4   | u32      | version, 1                                                                                    |
 * | 8   | u32      | header bytes, 136                                                                             |
 * | 12  | 32 bytes | SHA-256 of the collision.bin it was made for                                                  |
 * | 44  | 20 bytes | commit of Recast and Detour                                                                   |
 * | 64  | 32 bytes | SHA-256 of the bake program                                                                   |
 * | 96  | 9 f32    | cell, cell height, radius, height, climb, slope in degrees, jump, drop, swim depth; metres    |
 * | 132 | u32      | tile count, 1                                                                                 |
 * | 136 | per tile | u32 size, then the data of dtNavMesh::addTile, size a multiple of 4                           |
 *
 * Area ids of polygons: 1 walk, 2 swim. Area ids of off mesh links:
 *
 * | id | link  | joins                                                                  |
 * |----|-------|------------------------------------------------------------------------|
 * | 3  | jump  | two floors, both ways                                                  |
 * | 4  | drop  | a floor to a lower one, one way from its first end                     |
 * | 5  | shore | water and floor, both ways                                             |
 * | 6  | lift  | the floor beside the deck of a lift, from its place of rest to its     |
 * |    |       | other stop. The file says both ways, and level.json names the lifts    |
 * |    |       | that wait for a rider at their place of rest and never come back empty |
 * | 7  | dive  | two separate water surfaces, through an opening under water, both ways |
 *
 * The poly flag of an area id n is bit n - 1. A ladder is a way too, both ways, and a teleporter and a spring are one way each, but none is
 * a link of the file. They stand in level.json. */
#ifndef CORE_NAVMESH_H
#define CORE_NAVMESH_H

#include "core/space.h"

enum { NAV_WALK = 1, NAV_SWIM, NAV_JUMP, NAV_DROP, NAV_SHORE, NAV_LIFT, NAV_DIVE, NAV_LADDER, NAV_TELEPORTER, NAV_SPRING, NAV_KINDS };

typedef struct {
    Vec verts[6];
    int neighbours[6]; /* for each edge the number of the polygon behind it, else -1 */
    size_t count;
    int area;
} NavPoly;

typedef struct {
    Vec start, end;
    int kind;
    bool both;
} NavLink;

typedef struct {
    NavPoly *polys;
    size_t poly_count;
    NavLink *links;
    size_t link_count;
} NavMesh;

/* The mesh of a navmesh.bin that was made for a collision file. Any other form or base is refused. */
[[nodiscard]] NavMesh nav_read(Bytes data, Bytes collision);
/* Polygons and off mesh links of one Detour tile. */
[[nodiscard]] NavMesh nav_read_tile(Bytes tile);

/* The closest place of a polygon seen from above. Answers the sideways distance to it. */
[[nodiscard]] double nav_nearest(const NavPoly *poly, Vec point, Vec *at);
/* The polygon and the place on it for a point: at most 1.7 m sideways and 2 m below. area is 0 for any. -1 without such a floor. */
[[nodiscard]] int nav_snap(const NavMesh *mesh, Vec point, int area, Vec *at);

/* One byte for each pair of polygons: whether the second is one step away from the first. */
[[nodiscard]] uint8_t *nav_steps(const NavMesh *mesh);
/* Marks the polygons with a way from those that are marked already. back follows the steps the other way round. */
void nav_reach(const uint8_t *steps, size_t count, uint8_t *found, bool back);
/* Every swim polygon has a way to a walk polygon, else a bot that falls in never comes out. */
void nav_check_swim(const NavMesh *mesh, const uint8_t *steps);

#endif
