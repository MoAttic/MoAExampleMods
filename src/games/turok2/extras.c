/* What an arena gets beside its archive. The cartridge has no bots, so some of its places have a way out that only a player finds: a fall
 * of nine metres, or a swim up a flooded shaft. A ladder of the cartridge there gives a bot the way too. A raft gives the water of a closed
 * room a place to stand. */
#include <math.h>

#include "games/turok2/turok2.h"

enum { OBJECT_LADDER = 859, OBJECT_RAFT = 473, ACTOR_SCENERY = 3 };
static const double STEP = 0.6144;     /* metres that the game steps up or down */
static const double SEGMENT = 307.2;   /* source units of one ladder object */
static const double LIP = 0.46;        /* metres that a ladder stands before its wall, as in Sneaks N Ladders */
static const double HALF = 0.9;        /* metres of half a ladder across */
static const double FARTHEST = 30;     /* metres from a placement to the edge of its floor */
static const double FREEBOARD = 0.2;   /* metres of a raft over the water */
static const double STRIDE = 0.05;     /* metres of one step to the edge */
static const double CLEAR = 1.5;       /* metres before a ladder where its foot is looked for */

/* The highest floor at or under a height. */
static bool floor_under(const Triangles *solid, double x, double z, double top, double *found)
{
    bool any = false;
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        Vec across = triangle_normal(corner);
        double height;
        if (across.v[1] > 0.7 * vec_length(across) && triangle_over(corner, x, z, 1e-4, &height) && height <= top &&
            (!any || height > *found)) {
            *found = height;
            any = true;
        }
    }
    return any;
}

static void add_square(Triangles *solid, const Vec corner[static 4], int surface)
{
    PUSH(solid, (Triangle){{corner[0], corner[1], corner[2]}, surface});
    PUSH(solid, (Triangle){{corner[0], corner[2], corner[3]}, surface});
}

/* One flight from the edge of the floor at a place down to the next floor. Answers the place at its foot. */
static Vec add_flight(Cart *cart, const ArenaRow *row, const Archive *archive, PlacedObjects *placed, Triangles *solid,
                      const Triangles *floors, Vec from, const Extra *extra)
{
    double metres = arena_metres(row);
    static const double ways[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    static const int yaws[4] = {-16383, 0, 16383, 32767}; /* the object looks along +z of the level when it is not turned */
    const double *way = ways[extra->way];
    double top, base, edge = 0;
    NEED(floor_under(floors, from.v[0], from.v[2], from.v[1] + STEP, &top), "an extra ladder starts over no floor");
    for (double height = top; edge < FARTHEST; edge += STRIDE) {
        if (!floor_under(floors, from.v[0] + edge * way[0], from.v[2] + edge * way[1], top + STEP, &height) || height < top - STEP) {
            break;
        }
        top = height;
    }
    double x = from.v[0] + edge * way[0], z = from.v[2] + edge * way[1];
    Vec foot = {{x + CLEAR * way[0], 0, z + CLEAR * way[1]}};
    NEED(edge < FARTHEST && floor_under(floors, foot.v[0], foot.v[2], top - STEP, &base), "an extra ladder has no floor at its foot");
    foot.v[1] = base;
    double lip_by = LIP * row->size, half = HALF * row->size; /* of the drawn ladder, which grows with the level */
    double low = base, front_x = x + lip_by * way[0], front_z = z + lip_by * way[1], side_x = way[1] * half, side_z = -way[0] * half;
    const Vec climb[] = {{{front_x - side_x, low, front_z - side_z}}, {{front_x + side_x, low, front_z + side_z}},
                         {{front_x + side_x, top, front_z + side_z}}, {{front_x - side_x, top, front_z - side_z}}};
    const Vec lip[] = {climb[3], climb[2], {{x + side_x, top, z + side_z}}, {{x - side_x, top, z - side_z}}};
    add_square(solid, climb, SURFACE_CLIMB);
    add_square(solid, lip, SURFACE_GROUND);
    for (double height = top; height > base + STEP; height -= SEGMENT * metres) {
        Thing ladder = {.object = OBJECT_LADDER, .actor = ACTOR_SCENERY, .scale = {{0.5, 0.5, 0.5}}, .turn = yaw_quat(yaws[extra->way]),
                        .at = {{x / metres, height / metres - SEGMENT, -z / metres}}};
        PUSH(placed, placed_of(cart, archive, &ladder, metres));
    }
    return foot;
}

/* A still platform on the water over a placement. */
static void add_raft(Cart *cart, const ArenaRow *row, const Archive *archive, PlacedObjects *placed, Triangles *solid, Vec at, double water)
{
    double metres = arena_metres(row);
    Thing raft = {.object = OBJECT_RAFT, .actor = ACTOR_SCENERY, .scale = {{0.5, 0.5, 0.5}}, .turn = NO_TURN,
                  .at = {{at.v[0] / metres, (water + FREEBOARD * row->size) / metres, -at.v[2] / metres}}};
    PlacedObject object = placed_of(cart, archive, &raft, metres);
    Triangles faces = lift_faces(&object);
    for (size_t i = 0; i < faces.count; i++) {
        PUSH(solid, faces.items[i]);
    }
    PUSH(placed, object);
}

void extras_add(Cart *cart, const ArenaRow *row, const Archive *archive, const Json *surfaces, PlacedObjects *placed, Triangles *solid)
{
    const Triangles floors = *solid; /* before any extra */
    for (size_t i = 0; i < row->extra_count; i++) {
        const Extra *extra = &row->extras[i];
        NEED((size_t)extra->instance < archive->instances.count, "%s has no instance %d", row->id, extra->instance);
        Vec at = level_metres(archive->instances.items[extra->instance].at, arena_metres(row));
        if (extra->flights) {
            for (int flight = 0; flight < extra->flights; flight++) {
                at = add_flight(cart, row, archive, placed, solid, &floors, at, extra);
            }
        } else {
            double water = -INFINITY;
            for (size_t k = SURFACES; k < surfaces->count; k++) {
                water = fmax(water, json_get_number(surfaces->items[k], "water_y"));
            }
            NEED(water > -INFINITY, "%s has no water for a raft", row->id);
            add_raft(cart, row, archive, placed, solid, at, water);
        }
    }
}
