/* The pads of a level: boxes that send a fighter who enters them to another place, or throw him there. It names no game. */
#ifndef CORE_PADS_H
#define CORE_PADS_H

#include "core/catalog.h"
#include "core/collision.h"
#include "core/navmesh.h"

/* A place where a fighter enters a level. A scene has many with its number, and a teleporter leads to one. */
typedef struct {
    int key;
    Vec at;       /* source units */
    double yaw;   /* radians, as an instance turns */
    size_t level; /* its archive */
} Warp;

typedef struct {
    Warp *items;
    size_t count, room;
    Json *source; /* of the table */
} Warps;

/* The warp table of a cartridge, its bank "warps": a set of the numbers in order and of a row for each. */
[[nodiscard]] Warps warps_read(const Layout *layout, const Source *source);
/* The first warp with a number that lies in a level, or NULL when all of them lead elsewhere. */
[[nodiscard]] const Warp *warps_find(const Warps *warps, int key, size_t level);

/* The floor of a pad in the level, seen from above. The game wants a box, so a floor that does not fill the box around it, such as a square on
 * its corner, becomes a box of its own size about the same middle. */
typedef struct {
    double low[3], high[3], area;
} PadFloor;
[[nodiscard]] PadFloor pad_floor(void);
void pad_floor_add(PadFloor *floor, const Vec corner[static 3]);
[[nodiscard]] PadFloor pad_floor_round(Vec middle, double radius);

/* The lists teleporters and springs of a level.json. Places are metres of the level, with z turned over. */
typedef struct {
    Json *teleporters, *springs;
} Pads;
[[nodiscard]] Pads pads_new(void);
/* yaw is that of the warp in the source. The game counts the look of a fighter from -z, and z turns over. */
void pads_teleporter(Pads *pads, const PadFloor *floor, Vec to, double yaw);
/* The source throws a fighter from the middle of the pad to a place over the floor. bulge is how far his way is over the straight line in its
 * middle. The game wants the floor that he lands on and the top of the way over its higher end. */
void pads_spring(Pads *pads, const PadFloor *floor, Vec to, double bulge, const Triangles *solid);
/* Puts the lists that hold a pad into the level. */
void pads_set(Json *level, const Pads *pads);
/* Adds the pads of a level as ways of its navmesh. The navmesh file does not hold them, and the game reads them from the level too. */
void pad_ways(NavMesh *mesh, const Json *level);

#endif
