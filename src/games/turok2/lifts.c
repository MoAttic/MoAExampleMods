/* The platforms of a Turok 2 arena. Each rises or slides from where it rests to one other stop and back. */
#include <math.h>

#include "core/number.h"
#include "games/turok2/turok2.h"

static const double STEP = 0.6144;  /* metres that the game steps up or down */
static const double BESIDE = 1.25;  /* metres outside the footprint of a platform where its floors are looked for */
static const double LEVEL = 0.95;   /* a face whose normal points up by this much is a deck */
static const double SAME = 0.05;    /* metres within which two faces are one deck */

typedef struct {
    double low[3], high[3];
} Box;

static Box box_of(const Triangles *triangles)
{
    Box out = {{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
    for (size_t i = 0; i < 9 * triangles->count; i++) {
        double value = triangles->items[i / 9].corner[i / 3 % 3].v[i % 3];
        out.low[i % 3] = fmin(out.low[i % 3], value);
        out.high[i % 3] = fmax(out.high[i % 3], value);
    }
    return out;
}

Triangles lift_faces(const PlacedObject *placed)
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

/* The middle of the largest level face group of a platform. A rim may stand over it. */
static Vec deck_of(const Triangles *faces)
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
    NEED(best > 0, "a platform has no face to stand on");
    Box box = box_of(faces);
    return (Vec){{(box.low[0] + box.high[0]) / 2, height, (box.low[2] + box.high[2]) / 2}};
}

/* Whether a floor lies within a step of a deck, just outside the footprint of the platform. */
static bool floor_beside(const Triangles *floors, const Box *box, Vec move, double deck)
{
    enum { SIDES = 20 };
    double low[] = {box->low[0] + move.v[0] - BESIDE, box->low[2] + move.v[2] - BESIDE};
    double high[] = {box->high[0] + move.v[0] + BESIDE, box->high[2] + move.v[2] + BESIDE};
    for (int i = 0; i <= SIDES; i++) {
        double x = low[0] + i * (high[0] - low[0]) / SIDES, z = low[1] + i * (high[1] - low[1]) / SIDES, found;
        const double ring[4][2] = {{x, low[1]}, {x, high[1]}, {low[0], z}, {high[0], z}};
        for (size_t t = 0; t < 4 * floors->count; t++) {
            const Vec *corner = floors->items[t / 4].corner;
            if (triangle_normal(corner).v[1] > 0 && triangle_over(corner, ring[t % 4][0], ring[t % 4][1], 1e-4, &found) &&
                fabs(found - (deck + move.v[1])) <= STEP) {
                return true;
            }
        }
    }
    return false;
}

static Json *lift_row(const Thing *thing, size_t number, const PlacedObject *placed, const char *collision, Vec deck, Vec move,
                      const Platform *platform)
{
    Json *stops = json_list();
    json_push(stops, rounded_vec(deck));
    json_push(stops, rounded_vec(vec_add(deck, move)));
    return JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)}, {"instance", json_int((int64_t)number)},
                    {"node", json_text(placed->node)}, {"collision", json_text(collision)}, {"stops", stops},
                    {"speed", json_float(rounded(vec_length(move) / platform->seconds, 4))},
                    {"rest", json_floats((double[]){rounded(platform->rest[0], 4), rounded(platform->rest[1], 4)}, 2)},
                    {"leaves", lift_leaves(platform->word)});
}

Json *lifts_add(Pack *pack, Cart *cart, const char *base, const Archive *archive, double metres, PlacedObjects *placed,
                Triangles *solid)
{
    Json *out = json_list();
    Triangles floors = *solid; /* before any platform */
    for (size_t i = 0; i < archive->instances.count; i++) {
        const Thing *thing = &archive->instances.items[i];
        if (cart_actor(cart, thing->actor) != ACTOR_PLATFORM) {
            continue;
        }
        Platform platform = cart_platform(cart, thing->actor);
        PlacedObject object = placed_of(cart, archive, thing, metres);
        Triangles faces = lift_faces(&object);
        Box box = box_of(&faces);
        if (!faces.count || box.low[0] == box.high[0] || box.low[2] == box.high[2]) {
            continue; /* one of Experimentata has no width: the game draws nothing there and nobody stands on it */
        }
        Vec deck = deck_of(&faces);
        Vec move = level_metres((Vec){{platform.slide * sin(platform.angle), platform.rise, platform.slide * cos(platform.angle)}},
                                metres);
        bool moves = vec_length(move) > 0 && platform.seconds > 0;
        if (moves && floor_beside(&floors, &box, (Vec){0}, deck.v[1]) && floor_beside(&floors, &box, move, deck.v[1])) {
            object.node = text("lift%zu", i);
            const char *collision = text("%s/%s.bin", base, object.node);
            pack_add_from(pack, collision, collision_write_triangles(&faces), cart_model(cart, thing->object)->source);
            json_push(out, lift_row(thing, i, &object, collision, deck, move, &platform));
        } else {
            for (size_t k = 0; k < faces.count; k++) {
                PUSH(solid, faces.items[k]);
            }
        }
        PUSH(placed, object);
    }
    return out;
}
