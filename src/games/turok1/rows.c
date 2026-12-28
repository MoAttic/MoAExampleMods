/* Closes the rows of upright stone slabs around the arena.
 *
 * The cartridge stands its slabs apart: one is 122 units wide, and the next one starts 25 to 40 units further on. Its fog ends at 20 m in
 * the colour of the sky and hides that. A player of this arena sees further, and the sky shows between the slabs. So each slab grows along
 * its row until it meets the next one. Where two ends already run past each other, both slabs grow thicker until they touch. A wider gap
 * is a way and stays open. The sizes are in source units, so the rows close as they stand in the game at any scale. */
#include <math.h>

#include "games/turok1/turok1.h"

enum {
    SLAB = 289, /* the object of the slabs */
    ROUNDS = 6, /* two slabs at an angle need more than one step until they touch */
    WAY = 80,   /* units: the widest gap of a row */
    SLIT = 30,  /* units: the widest gap between two ends that run past each other */
    SEAL = 1,   /* units that two slabs reach into each other where a row bends */
};

/* A slab in metres, seen from above. */
typedef struct {
    Placement *place;
    double middle[2], along[2]; /* along is the direction of the row */
    double across[2];           /* of its thickness, a quarter turn from along */
    double low, high;           /* the two ends from the middle, along the row */
    double depth;               /* half of its thickness */
    double offset;              /* from the middle to the half of the thickness */
    double foot, top;
    int axis;                   /* of the object that lies along the row */
    double grown[2];            /* what the low and the high end gain */
    double thicker;             /* what half of the thickness gains */
} Slab;

static Slab slab_of(Library *library, Placement *place)
{
    const SceneObject *object = library_object(library, place->object);
    double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY}, turn[3][3];
    for (size_t b = 0; b < object->count; b++) {
        for (size_t i = 0; i < 3 * object->items[b].vertices.count; i++) {
            double value = object->items[b].vertices.items[i / 3].position[i % 3];
            low[i % 3] = fmin(low[i % 3], value);
            high[i % 3] = fmax(high[i % 3], value);
        }
    }
    NEED(object->count && place->turns < 0, "the slab object %d is no free scenery that draws", SLAB);
    quat_rows(place->quat, turn);
    double size[3];
    for (int k = 0; k < 3; k++) {
        size[k] = place->scale.v[k] * TUROK1_METRES;
    }
    int axis = (high[0] - low[0]) * size[0] >= (high[2] - low[2]) * size[2] ? 0 : 2, across = 2 - axis;
    double y = place->at.v[1] * TUROK1_METRES;
    return (Slab){.place = place, .middle = {place->at.v[0] * TUROK1_METRES, place->at.v[2] * TUROK1_METRES},
                  .along = {turn[0][axis], turn[2][axis]}, .across = {turn[0][across], turn[2][across]},
                  .low = low[axis] * size[axis], .high = high[axis] * size[axis],
                  .depth = (high[across] - low[across]) * size[across] / 2,
                  .offset = (high[across] + low[across]) * size[across] / 2, .foot = y + low[1] * size[1], .top = y + high[1] * size[1],
                  .axis = axis};
}

static void end_of(const Slab *slab, int side, double out[static 2])
{
    double reach = side ? slab->high : slab->low;
    out[0] = slab->middle[0] + slab->along[0] * reach;
    out[1] = slab->middle[1] + slab->along[1] * reach;
}

/* The end of another slab that lies nearest ahead of an end, as twice its slab plus its side, or -1 when the next one is a way off. */
static long partner_of(const Slab *slabs, size_t count, size_t end, double *ahead, double *beside)
{
    const Slab *slab = &slabs[end / 2];
    double from[2], nearest = WAY * TUROK1_METRES, sign = end % 2 ? 1 : -1;
    long out = -1;
    end_of(slab, (int)(end % 2), from);
    for (size_t i = 0; i < 2 * count; i++) {
        const Slab *other = &slabs[i / 2];
        double to[2], shared = fmin(slab->top, other->top) - fmax(slab->foot, other->foot);
        if (other == slab || shared < (slab->top - slab->foot) / 2) {
            continue;
        }
        end_of(other, (int)(i % 2), to);
        double way[2] = {to[0] - from[0], to[1] - from[1]}, away = hypot(way[0], way[1]);
        double forward = sign * (way[0] * slab->along[0] + way[1] * slab->along[1]);
        if (away < nearest && forward > 0) {
            nearest = away;
            out = (long)i;
            *ahead = forward;
            *beside = fabs(way[0] * slab->along[1] - way[1] * slab->along[0]);
        }
    }
    return out;
}

/* Grows one end of a slab. Two ends that are nearest to each other meet half way. Where the other one turns to a third slab, this one
 * goes the whole way. Where the row bends the outer corners lie further apart, so the slab reaches a little more. */
static void grow(Slab *slabs, size_t count, size_t end)
{
    Slab *slab = &slabs[end / 2];
    double ahead, beside, unused[2];
    long partner = partner_of(slabs, count, end, &ahead, &beside);
    if (partner < 0) {
        return;
    }
    const Slab *other = &slabs[partner / 2];
    bool mutual = partner_of(slabs, count, (size_t)partner, &unused[0], &unused[1]) == (long)end;
    double bend = fabs(slab->along[0] * other->along[1] - slab->along[1] * other->along[0]);
    slab->grown[end % 2] = (mutual ? ahead / 2 : ahead) + bend * (slab->depth + beside) + (bend > 0.01 ? SEAL * TUROK1_METRES : 0);
}

/* How far a point lies from a slab, seen from above. */
static double apart(const Slab *slab, const double point[static 2])
{
    double way[2] = {point[0] - slab->middle[0], point[1] - slab->middle[1]};
    double along = way[0] * slab->along[0] + way[1] * slab->along[1], across = way[0] * slab->across[0] + way[1] * slab->across[1];
    return hypot(fmax(0, fmax(slab->low - along, along - slab->high)), fmax(0, fabs(across - slab->offset) - slab->depth));
}

/* The least way from the two corners and the middle of an end to another slab. */
static double end_apart(const Slab *slab, int side, const Slab *other)
{
    double least = INFINITY, reach = side ? slab->high : slab->low;
    for (int k = -1; k <= 1; k++) {
        double across = slab->offset + k * slab->depth;
        least = fmin(least, apart(other, (double[]){slab->middle[0] + slab->along[0] * reach + slab->across[0] * across,
                                                    slab->middle[1] + slab->along[1] * reach + slab->across[1] * across}));
    }
    return least;
}

/* The slab nearest to an end. */
static size_t nearest_to(const Slab *slabs, size_t count, size_t end, double *least)
{
    const Slab *slab = &slabs[end / 2];
    size_t out = 0;
    *least = INFINITY;
    for (size_t i = 0; i < count; i++) {
        double shared = fmin(slab->top, slabs[i].top) - fmax(slab->foot, slabs[i].foot);
        double gap = end_apart(slab, (int)(end % 2), &slabs[i]);
        if (i != end / 2 && shared >= (slab->top - slab->foot) / 2 && gap < *least) {
            *least = gap;
            out = i;
        }
    }
    return out;
}

/* Thickens two slabs whose ends run past each other and touch nothing. */
static void thicken(Slab *slabs, size_t count, size_t end)
{
    double gap, back;
    size_t other = nearest_to(slabs, count, end, &gap);
    double seal = SEAL * TUROK1_METRES, slit = SLIT * TUROK1_METRES;
    if (gap < seal || gap >= slit) {
        return;
    }
    for (size_t e = 2 * other; e < 2 * other + 2; e++) {
        if (nearest_to(slabs, count, e, &back) == end / 2 && back >= seal && back < slit) {
            double more = (fmin(gap, back) + seal) / 2;
            slabs[end / 2].thicker += more;
            slabs[end / 2].depth += more;
            slabs[other].thicker += more;
            slabs[other].depth += more;
        }
    }
}

/* Stretches a placement along one axis of its object, so that its low and its high side each gain their part. */
static void stretch(Slab *slab, int axis, const double way[static 2], double low, double high, double grown_low, double grown_high)
{
    double by = (high - low + grown_low + grown_high) / (high - low), shift = (low - grown_low - low * by) / TUROK1_METRES;
    slab->place->scale.v[axis] *= by;
    slab->place->at.v[0] += way[0] * shift;
    slab->place->at.v[2] += way[1] * shift;
}

void level_close_rows(Level *level, Library *library)
{
    struct {
        Slab *items;
        size_t count, room;
    } slabs = {0};
    for (size_t i = 0; i < level->placements.count; i++) {
        if (level->placements.items[i].object == SLAB) {
            PUSH(&slabs, slab_of(library, &level->placements.items[i]));
        }
    }
    for (size_t i = 0; i < 2 * slabs.count; i++) {
        grow(slabs.items, slabs.count, i);
    }
    for (size_t i = 0; i < slabs.count; i++) {
        Slab *slab = &slabs.items[i];
        stretch(slab, slab->axis, slab->along, slab->low, slab->high, slab->grown[0], slab->grown[1]);
        slab->low -= slab->grown[0];
        slab->high += slab->grown[1];
    }
    for (size_t i = 0; i < 2 * slabs.count * ROUNDS; i++) {
        thicken(slabs.items, slabs.count, i % (2 * slabs.count));
    }
    for (size_t i = 0; i < slabs.count; i++) {
        Slab *slab = &slabs.items[i];
        double half = slab->depth - slab->thicker;
        stretch(slab, 2 - slab->axis, slab->across, slab->offset - half, slab->offset + half, slab->thicker, slab->thicker);
    }
}
