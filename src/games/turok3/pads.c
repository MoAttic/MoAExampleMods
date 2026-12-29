/* The teleporters and the springs of a Turok 3 arena. A teleporter is a round device with the number of a warp. A spring is a region that throws
 * whoever stands on it. Its way is no matter of speed: the program moves the fighter along start + (to - start) t, and 4 bulge (t - t t)
 * higher, for t from 0 to 1 in the seconds that the region names. */
#include "games/turok3/turok3.h"

enum { RADIUS = 0x1C, WARP_NUMBER = 0x24 }; /* of the record of a device */

Pads turok3_pads(const Archive *archive, size_t level, const Things *instances, const Actors *actors, const Warps *warps, const Triangles *solid)
{
    Pads out = pads_new();
    for (size_t i = 0; i < instances->count; i++) {
        const Thing *thing = &instances->items[i];
        if (actor_at(actors, thing->actor).type != ACTOR_WARP) {
            continue;
        }
        Bytes record = member(&actors->records, (size_t)thing->actor);
        const Warp *warp = warps_find(warps, (int)be32(record, WARP_NUMBER), level);
        NEED(warp, "the teleporter of the instance %zu leads out of its level", i);
        PadFloor floor = pad_floor_round(level_metres(thing->at, TUROK3_METRES), be_float(record, RADIUS) * TUROK3_METRES);
        pads_teleporter(&out, &floor, level_metres(warp->at, TUROK3_METRES), warp->yaw);
    }
    for (size_t i = 0; i < archive->throws.count; i++) {
        const Throw *throw = &archive->throws.items[i];
        pads_spring(&out, &throw->floor, level_metres(throw->to, TUROK3_METRES), throw->bulge * TUROK3_METRES, solid);
    }
    return out;
}
