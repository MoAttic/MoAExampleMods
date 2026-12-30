/* The platforms of a Turok 2 arena. The cartridge moves them. An arena of the game has no moving part, so each stands still where it rests,
 * drawn and solid. */
#include <math.h>

#include "games/turok2/turok2.h"

Triangles object_faces(const PlacedObject *placed)
{
    Triangles out = {0};
    for (size_t b = 0; b < placed->batches.count; b++) {
        const Batch *batch = &placed->batches.items[b];
        for (size_t f = 0; f < batch->faces.count; f++) {
            Triangle face = {0};
            for (int k = 0; k < 3; k++) {
                face.corner[k] = matrix_apply(&placed->matrix, batch->corners[batch->faces.items[f].corner[k]].position);
            }
            PUSH(&out, face);
        }
    }
    return out;
}

/* Whether a thing is so thin along x or z that nobody stands on it. */
static bool is_thin(const Triangles *faces)
{
    double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
    for (size_t i = 0; i < 9 * faces->count; i++) {
        double value = faces->items[i / 9].corner[i / 3 % 3].v[i % 3];
        low[i % 3] = fmin(low[i % 3], value);
        high[i % 3] = fmax(high[i % 3], value);
    }
    return !faces->count || low[0] == high[0] || low[2] == high[2];
}

void platforms_add(Cart *cart, const Archive *archive, double metres, PlacedObjects *placed, Triangles *solid)
{
    for (size_t i = 0; i < archive->instances.count; i++) {
        const Thing *thing = &archive->instances.items[i];
        if (cart_actor(cart, thing->actor) != ACTOR_PLATFORM) {
            continue;
        }
        PlacedObject object = placed_of(cart, archive, thing, metres);
        Triangles faces = object_faces(&object);
        if (is_thin(&faces)) {
            continue; /* one of Experimentata has no width: the game draws nothing there and nobody stands on it */
        }
        for (size_t k = 0; k < faces.count; k++) {
            PUSH(solid, faces.items[k]);
        }
        PUSH(placed, object);
    }
}
