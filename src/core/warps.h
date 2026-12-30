/* The places where a fighter enters the levels of a cartridge. It names no game. */
#ifndef CORE_WARPS_H
#define CORE_WARPS_H

#include "core/catalog.h"
#include "core/space.h"

/* A place where a fighter enters a level. A scene has many with its number. */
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

#endif
