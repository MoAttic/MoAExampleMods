/* The teleporters of a Turok 2 arena. A region of the walked mesh with two flags and the number of a warp sends whoever walks on it there. A
 * number may name more than one place, and then the pad leads to the first one. */
#include "games/turok2/turok2.h"

enum { FLAGS = 68, WARP_NUMBER = 72, SENDS = 0x240000 };

Pads turok2_pads(const Archive *archive, size_t level, const Warps *warps, double metres)
{
    Pads out = pads_new();
    for (size_t r = 0; r < archive->regions.count; r++) {
        Bytes region = archive->regions.items[r];
        int number = (int)be16(region, WARP_NUMBER);
        if ((be32(region, FLAGS) & SENDS) != SENDS || !number) {
            continue;
        }
        const Warp *warp = warps_find(warps, number, level);
        NEED(warp, "%s: the pad of the region %zu leads out of its level", archive->name, r);
        PadFloor floor = pad_floor();
        for (size_t i = 0; i < archive->triangle_count; i++) {
            Vec corner[3];
            for (int k = 0; k < 3; k++) {
                corner[k] = level_metres(archive->points[archive->triangles[i].corner[k]], metres);
            }
            if ((size_t)archive->triangles[i].region == r) {
                pad_floor_add(&floor, corner);
            }
        }
        pads_teleporter(&out, &floor, level_metres(warp->at, metres), warp->yaw);
    }
    return out;
}
