/* The rafts that an arena gets beside its archive. The cartridge has no bots, and some of its closed rooms are all water. A raft gives such a
 * room a place to stand. */
#include <math.h>

#include "games/turok2/turok2.h"

enum { OBJECT_RAFT = 473, ACTOR_SCENERY = 3 };
static const double FREEBOARD = 0.2; /* metres of a raft over the water */

/* A still platform on the water over a placement. */
static void add_raft(Cart *cart, const ArenaRow *row, const Archive *archive, PlacedObjects *placed, Triangles *solid, Vec at, double water)
{
    double metres = arena_metres(row);
    Thing raft = {.object = OBJECT_RAFT, .actor = ACTOR_SCENERY, .scale = {{0.5, 0.5, 0.5}}, .turn = NO_TURN,
                  .at = {{at.v[0] / metres, (water + FREEBOARD * row->size) / metres, -at.v[2] / metres}}};
    PlacedObject object = placed_of(cart, archive, &raft, metres);
    Triangles faces = object_faces(&object);
    for (size_t i = 0; i < faces.count; i++) {
        PUSH(solid, faces.items[i]);
    }
    PUSH(placed, object);
}

void rafts_add(Cart *cart, const ArenaRow *row, const Archive *archive, const Json *surfaces, PlacedObjects *placed, Triangles *solid)
{
    for (size_t i = 0; i < row->raft_count; i++) {
        int instance = row->rafts[i];
        NEED((size_t)instance < archive->instances.count, "%s has no instance %d", row->id, instance);
        double water = -INFINITY;
        for (size_t k = SURFACES; k < surfaces->count; k++) {
            water = fmax(water, json_get_number(surfaces->items[k], "water_y"));
        }
        NEED(water > -INFINITY, "%s has no water for a raft", row->id);
        add_raft(cart, row, archive, placed, solid, level_metres(archive->instances.items[instance].at, arena_metres(row)), water);
    }
}
