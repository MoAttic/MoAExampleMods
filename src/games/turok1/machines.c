/* The machines of an arena: doors, slabs, movers, portals and gates. They are instances and not scenery.
 *
 * All of it was read from the game's own code and holds for Turok 1 only. Byte 78 of an actor row is signed, and its meaning depends on
 * the type of the actor. A door or a slab stays open for that many seconds. A mover travels by it, up or down: type 310 by 5 steps of
 * 10.24 units for each count and type 311 by one step. Byte 74 is the seconds of that way, and the half word at byte 66 the seconds that
 * the mover waits at its far stop, or 0 when it waits there for its next event.
 *
 * So the lifts of the game are movers. Type 303 is a slab that hangs over its opening and comes down for some seconds. Of its 29
 * instances only the six of archive 3 draw anything, and the others hold an effect.
 *
 * An arena has no switch and no event. So whatever stands on the ground of the arena and would part it stands open, a door in the last
 * frame of its opening and a bar that sinks at its far stop. One that rises would hang in the air. What stays shut there is solid. A mover that carries ground of the walked mesh at its
 * far stop only stands there, or a fighter would walk on air. All else stands at rest and leaves the ground alone. */
#include <math.h>

#include "core/collision.h"
#include "core/level.h"
#include "core/number.h"
#include "core/seeds.h"
#include "games/turok1/turok1.h"

enum { DOOR = 300, SLAB = 303, MOVER = 310, FINE_MOVER = 311, PORTAL = 317, GATE = 321 };
enum { WAIT_AT = 66, SECONDS_AT = 74, TRAVEL_AT = 78 }; /* in an actor row */
static const double TRAVEL = 10.24;                     /* source units: one step of a way */
static const double STEP = 0.6144;   /* metres that the game steps up or down */
static const double BESIDE = 1.25;   /* metres from a machine to the middle of a fighter who stands clear of it */
static const double TALL = 3.6864;   /* metres: a fighter, who has to fit under a machine */
static const double LOW = TALL / 2;  /* metres: half of a fighter. A machine that stands lower over the ground closes no way */
static const double WIDE = 1.6384;   /* metres: a fighter from side to side, the least that a deck measures */
static const double LEVEL = 0.95;    /* a face whose normal points up by this much is a deck */
static const double SAME = 0.05;     /* metres within which two faces are one deck, and a corner lies on the edge of it */
static const double SQUARE = 1.5;    /* a machine whose sides differ by less has no thin side to walk through */
static const double BOARD = 1, LEAVE = 2; /* seconds, authored: to step on a lift, and off one that waits for an event of the game */

static bool stands(int type)
{
    return type == DOOR || type == SLAB || type == MOVER || type == FINE_MOVER || type == PORTAL || type == GATE;
}

/* The way of a mover in source units, up when it is positive. */
static double travel_of(const Level *level, const Thing *thing)
{
    int count = s8(member(&level->actors, (size_t)thing->actor), TRAVEL_AT);
    return thing->type == MOVER ? 5 * count * TRAVEL : thing->type == FINE_MOVER ? count * TRAVEL : 0;
}

typedef struct {
    double low[3], high[3];
} Bounds;

static Bounds bounds_of(const Triangles *faces)
{
    Bounds out = {{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
    for (size_t i = 0; i < 9 * faces->count; i++) {
        double value = faces->items[i / 9].corner[i / 3 % 3].v[i % 3];
        out.low[i % 3] = fmin(out.low[i % 3], value);
        out.high[i % 3] = fmax(out.high[i % 3], value);
    }
    return out;
}

static Triangles faces_of(Library *library, const Placement *place)
{
    Triangles out = {0};
    placement_faces(library, place, &out);
    return out;
}

/* The ground of a level that joins a place, one byte for each triangle, or NULL for all of it without a place. */
static const uint8_t *island_of(const Level *level, const Vec *home)
{
    if (!home) {
        return nullptr;
    }
    Vec *points = mem(level->point_count, sizeof *points);
    Face *faces = mem(level->triangle_count, sizeof *faces);
    for (size_t i = 0; i < level->point_count; i++) {
        points[i] = vec_scaled(level->points[i], TUROK1_METRES);
    }
    for (size_t i = 0; i < level->triangle_count; i++) {
        memcpy(faces[i].corner, level->triangles[i].corner, sizeof faces[i].corner);
    }
    return soup_island(&(Soup){.points = points, .point_count = level->point_count, .faces = faces, .face_count = level->triangle_count},
                       nullptr, *home);
}

/* The ground of a level that a fighter stands on, in metres, or only the marked part of it. */
static Triangles floors_of(const Level *level, const uint8_t *marked)
{
    static const double STAND = 0.7;
    Triangles out = {0};
    for (size_t i = 0; i < level->triangle_count; i++) {
        Triangle face = {.surface = (int)i};
        for (int k = 0; k < 3; k++) {
            face.corner[k] = vec_scaled(level->points[level->triangles[i].corner[k]], TUROK1_METRES);
        }
        Vec normal = triangle_normal(face.corner);
        if (normal.v[1] > STAND * vec_length(normal) && (!marked || marked[i])) {
            PUSH(&out, face);
        }
    }
    return out;
}

/* Whether a floor lies at a place between two heights. */
static bool floor_at(const Triangles *floors, double x, double z, double low, double high)
{
    double height;
    for (size_t i = 0; i < floors->count; i++) {
        if (triangle_over(floors->items[i].corner, x, z, 1e-4, &height) && height >= low && height <= high) {
            return true;
        }
    }
    return false;
}

/* Whether a machine closes a way over the ground: the floor goes on at both sides, and no fighter fits under it or steps over it. A flat
 * machine is passed along its thin side, a square one along either. */
static bool parts(const Triangles *floors, const Triangles *faces, const Placement *place)
{
    double turn[3][3], low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY};
    quat_rows(place->quat, turn);
    const double way[2][2] = {{turn[0][0], turn[2][0]}, {turn[0][2], turn[2][2]}};
    for (size_t i = 0; i < 6 * faces->count; i++) {
        const double *at = faces->items[i / 6].corner[i / 2 % 3].v;
        double along = at[0] * way[i % 2][0] + at[2] * way[i % 2][1];
        low[i % 2] = fmin(low[i % 2], along);
        high[i % 2] = fmax(high[i % 2], along);
    }
    Bounds box = bounds_of(faces);
    double size[] = {high[0] - low[0], high[1] - low[1]}, foot = box.low[1] - TALL, top = box.high[1] - LOW;
    for (int k = 0; k < 2; k++) {
        if (size[k] >= SQUARE * size[1 - k]) {
            continue; /* the broad side */
        }
        bool both = true;
        for (int side = 0; side < 2; side++) {
            double along = side ? high[k] + BESIDE : low[k] - BESIDE, across = (low[1 - k] + high[1 - k]) / 2;
            double x = along * way[k][0] + across * way[1 - k][0], z = along * way[k][1] + across * way[1 - k][1];
            both = both && floor_at(floors, x, z, foot, top);
        }
        if (both) {
            return true;
        }
    }
    return false;
}

/* Whether the ground over the middle of a machine lies on its top. */
static bool carries(const Triangles *floors, const Bounds *box, double way)
{
    double top = box->high[1] + way;
    return floor_at(floors, (box->low[0] + box->high[0]) / 2, (box->low[2] + box->high[2]) / 2, top - STEP, top + STEP);
}

/* The middle of the largest level part of a machine and the box around that part. False when nobody could stand on it. */
static bool deck_of(const Triangles *faces, Vec *middle, Bounds *deck)
{
    double best = 0, height = 0;
    for (size_t i = 0; i < faces->count; i++) {
        double area = 0, at = faces->items[i].corner[0].v[1];
        for (size_t k = 0; k < faces->count; k++) {
            Vec across = triangle_normal(faces->items[k].corner);
            bool is_level = across.v[1] > LEVEL * vec_length(across);
            area += is_level && fabs(faces->items[k].corner[0].v[1] - at) < SAME ? across.v[1] : 0;
        }
        if (area > best || (area == best && at > height)) {
            best = area;
            height = at;
        }
    }
    Triangles top = {0};
    for (size_t k = 0; k < faces->count && best > 0; k++) {
        Vec across = triangle_normal(faces->items[k].corner);
        if (across.v[1] > LEVEL * vec_length(across) && fabs(faces->items[k].corner[0].v[1] - height) < SAME) {
            PUSH(&top, faces->items[k]);
        }
    }
    *deck = bounds_of(&top);
    *middle = (Vec){{(deck->low[0] + deck->high[0]) / 2, height, (deck->low[2] + deck->high[2]) / 2}};
    return deck->high[0] - deck->low[0] >= WIDE && deck->high[2] - deck->low[2] >= WIDE;
}

/* Whether a floor lies between two heights just outside of a deck, in front of the middle half of a side. One that comes near a corner only
 * is too far to step to. */
static bool floor_beside(const Triangles *floors, const Bounds *deck, double from, double to)
{
    enum { PLACES = 20 };
    double low[] = {deck->low[0] - BESIDE, deck->low[2] - BESIDE}, high[] = {deck->high[0] + BESIDE, deck->high[2] + BESIDE};
    for (int i = 0; i <= PLACES; i++) {
        double part = 0.25 + 0.5 * i / PLACES;
        double x = deck->low[0] + part * (deck->high[0] - deck->low[0]), z = deck->low[2] + part * (deck->high[2] - deck->low[2]);
        const double ring[4][2] = {{x, low[1]}, {x, high[1]}, {low[0], z}, {high[0], z}};
        for (int k = 0; k < 4; k++) {
            if (floor_at(floors, ring[k][0], ring[k][1], from, to)) {
                return true;
            }
        }
    }
    return false;
}

/* Takes the ground on a deck out of the level. The lift takes it along. */
static void lift_ground(Level *level, const Bounds *deck, double height)
{
    Walked *kept = mem(level->triangle_count, sizeof *kept);
    size_t count = 0;
    for (size_t i = 0; i < level->triangle_count; i++) {
        bool on = true;
        for (int k = 0; k < 3; k++) {
            Vec at = vec_scaled(level->points[level->triangles[i].corner[k]], TUROK1_METRES);
            on = on && at.v[0] > deck->low[0] - SAME && at.v[0] < deck->high[0] + SAME && at.v[2] > deck->low[2] - SAME &&
                 at.v[2] < deck->high[2] + SAME && fabs(at.v[1] - height) <= STEP;
        }
        if (!on) {
            kept[count++] = level->triangles[i];
        }
    }
    level->triangles = kept;
    level->triangle_count = count;
}

/* Makes a lift of a mover with a floor beside both of its stops. A bar in a tunnel may have ground over the tunnel beside its top. It has a
 * floor beside its foot too, deep under the top, and is no lift. own is the part of the floors that the navmesh covers, and number the
 * place of the mover in the instances of level.json. */
static bool add_lift(Machines *machines, Level *level, const Triangles *floors, const Triangles *own, const Thing *thing, Placement *place,
                     const Triangles *faces, size_t number)
{
    Bytes actor = member(&level->actors, (size_t)thing->actor);
    double way = travel_of(level, thing) * TUROK1_METRES;
    unsigned seconds = u8(actor, SECONDS_AT);
    int wait = be16s(actor, WAIT_AT);
    Vec middle;
    Bounds deck;
    if (way == 0 || !seconds || !deck_of(faces, &middle, &deck)) {
        return false;
    }
    double foot = bounds_of(faces).low[1] - STEP, rest = middle.v[1], far = rest + way;
    if (floor_beside(floors, &deck, foot, rest - LOW) || !floor_beside(own, &deck, rest - STEP, rest + STEP) ||
        !floor_beside(own, &deck, far - STEP, far + STEP)) {
        return false;
    }
    NEED(wait >= 0, "the mover actor %d waits for %d seconds", thing->actor, wait);
    place->node = text("lift%zu", number);
    const char *collision = text("%s/%s.bin", machines->base, place->node);
    pack_add_from(machines->pack, collision, collision_write_triangles(faces), library_source(machines->library, thing->object));
    Json *stops = json_list();
    json_push(stops, rounded_vec(middle));
    json_push(stops, rounded_vec((Vec){{middle.v[0], middle.v[1] + way, middle.v[2]}}));
    json_push(machines->lifts,
              JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)}, {"instance", json_int((int64_t)number)},
                       {"node", json_text(place->node)}, {"collision", json_text(collision)}, {"stops", stops},
                       {"speed", json_float(rounded(fabs(way) / seconds, 4))},
                       {"rest", json_floats((double[]){BOARD, wait ? wait : LEAVE}, 2)}));
    lift_ground(level, &deck, middle.v[1]);
    lift_ground(level, &deck, middle.v[1] + way);
    return true;
}

/* Where a machine that is no lift stands. */
static Placement settled(Machines *machines, const Level *level, const Triangles *floors, const Thing *thing, Placement place,
                         const Triangles *faces)
{
    double way = travel_of(level, thing);
    Placement other = place;
    other.at.v[1] += way;
    if (thing->type == DOOR && library_opens(machines->library, thing->object)) {
        other.pose = POSE_OPEN;
    }
    if (!parts(floors, faces, &place)) {
        Bounds box = bounds_of(faces);
        return way != 0 && !carries(floors, &box, 0) && carries(floors, &box, way * TUROK1_METRES) ? other : place;
    }
    Triangles moved = faces_of(machines->library, &other);
    if ((way < 0 || other.pose == POSE_OPEN) && !parts(floors, &moved, &other)) {
        return other;
    }
    if (thing->type == DOOR) { /* it opens to a side and still stands over the ground there */
        NEED(other.pose == POSE_OPEN, "the door object %d parts the arena and has no clip that opens it", thing->object);
        return other;
    }
    for (size_t i = 0; i < faces->count; i++) {
        PUSH(machines->solid, faces->items[i]);
    }
    return place;
}

void level_machines(Machines *machines, Level *level, const Box *box)
{
    Triangles floors = floors_of(level, nullptr), own = floors_of(level, island_of(level, machines->home)); /* before any lift */
    size_t number = 0;
    for (size_t i = 0; i < level->instances.count; i++) {
        const Thing *thing = &level->instances.items[i];
        if (!box_holds(box, thing->at)) {
            continue;
        }
        size_t listed = number++;
        if (!stands(thing->type) || !library_object(machines->library, thing->object, POSE_REST)->count) {
            continue;
        }
        double half = thing->yaw / 32767.0 * M_PI / 2;
        Placement place = {.object = thing->object, .variation = turok1_variation(&level->actors, thing->actor), .pose = POSE_REST,
                           .at = thing->at, .scale = thing->scale, .turns = -1, .quat = {{0, sin(half), 0, cos(half)}}};
        Triangles faces = faces_of(machines->library, &place);
        if (!add_lift(machines, level, &floors, &own, thing, &place, &faces, listed)) {
            place = settled(machines, level, &floors, thing, place, &faces);
        }
        PUSH(machines->drawn, place);
    }
}
