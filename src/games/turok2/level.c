/* The level files of one Turok 2 arena. The scenery and the props of an archive stand in the arena. A door with floor on both sides stands
 * open and is left out, and one at the end of the walked mesh is shut. Animals, pickups and the player are not drawn. */
#include <math.h>

#include "core/number.h"
#include "games/turok2/turok2.h"

static const double FITTING = 0.9; /* of the scenery rows that draw, at least this share fills its bounds, else the rows are misread */
static const double SLACK = 13;    /* source units, a step of a byte box and what the rows cut off */

static Matrix matrix_of(const Thing *thing, double metres)
{
    return level_placement(thing->at, thing->scale, thing->turn, metres);
}

static void check_rows(const Archive *archive, Cart *cart, const char *id, double metres)
{
    size_t drawing = 0, fitting = 0;
    for (size_t i = 0; i < archive->scenery.count; i++) {
        const Thing *thing = &archive->scenery.items[i];
        const Batches *batches = &cart_model(cart, thing->object)->batches;
        Matrix matrix = matrix_of(thing, metres);
        drawing += batches->count > 0;
        fitting += level_fits(&matrix, thing->bounds, SLACK, batches, metres);
    }
    NEED((double)fitting >= FITTING * (double)drawing, "%s: only %zu of %zu scenery rows fill their bounds", id, fitting, drawing);
}

PlacedObject placed_of(Cart *cart, const Thing *thing, double metres)
{
    PlacedObject out = {.object = thing->object, .variation = cart_variation(cart, thing->actor), .matrix = matrix_of(thing, metres)};
    const Batches *batches = &cart_model(cart, thing->object)->batches;
    for (size_t i = 0; i < batches->count; i++) {
        if (level_picture_add(&cart->pictures, &batches->items[i])) {
            PUSH(&out.batches, batches->items[i]);
        }
    }
    return out;
}

/* Everything that the arena draws. */
static PlacedObjects stand(const Archive *archive, Cart *cart, double metres, const Triangles *floors)
{
    PlacedObjects out = {0};
    for (size_t i = 0; i < archive->scenery.count + archive->instances.count; i++) {
        bool still = i < archive->scenery.count;
        const Thing *thing = still ? &archive->scenery.items[i] : &archive->instances.items[i - archive->scenery.count];
        uint32_t kind = still ? ACTOR_PROP : cart_actor(cart, thing->actor);
        if (kind != ACTOR_PROP && (kind != ACTOR_DOOR || !cart_model(cart, thing->object)->batches.count)) {
            continue;
        }
        PlacedObject placed = placed_of(cart, thing, metres);
        if (placed.batches.count && (kind != ACTOR_DOOR || !ground_leads_on(&placed, floors))) {
            PUSH(&out, placed);
        }
    }
    return out;
}

static Json *place(const Thing *thing, double metres) { return rounded_vec(level_metres(thing->at, metres)); }

static Json *level_document(const ArenaRow *row, const char *base, const Archive *archive, const Starts *entries)
{
    Json *starts = json_list(), *instances = json_list(), *pickups = json_list();
    double metres = arena_metres(row);
    for (size_t i = 0; i < entries->count; i++) {
        const Start *start = &entries->items[i];
        json_push(starts, JSON_NEW({"source", json_int(start->row)}, {"position", rounded_vec(level_metres(start->at, metres))},
                                   {"yaw", json_float(rounded(-start->yaw, 5) + 0.0)}));
    }
    for (size_t i = 0; i < archive->instances.count; i++) {
        const Thing *thing = &archive->instances.items[i];
        const double *scale = thing->scale.v;
        Json *size = json_floats((double[]){rounded(scale[0], 5), rounded(scale[1], 5), rounded(scale[2], 5)}, 3);
        json_push(instances, JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)},
                                      {"position", place(thing, metres)}, {"scale", size}));
    }
    for (size_t i = 0; i < archive->pickups.count; i++) {
        const Thing *thing = &archive->pickups.items[i];
        json_push(pickups, JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)},
                                    {"position", place(thing, metres)}, {"radius", json_float(rounded(thing->radius * metres, 4))}));
    }
    return JSON_NEW({"schema", json_text("motech.level/1")}, {"name", json_text(row->id)},
                    {"geometry", json_text(text("%s/level.glb", base))}, {"collision", json_text(text("%s/collision.bin", base))},
                    {"starts", starts}, {"instances", instances}, {"pickups", pickups});
}

/* A texture of the matches holds one picture for each set, and its actor would run through them all. The water has pictures that move and
 * stands in no object with such a texture. */
static void choose_set(PlacedObjects *placed, const LevelPictures *pictures, int set)
{
    for (size_t i = 0; i < placed->count; i++) {
        PlacedObject *item = &placed->items[i];
        for (size_t b = 0; b < item->batches.count; b++) {
            const LevelPicture *picture = level_picture(pictures, &item->batches.items[b]);
            if (picture && picture->count == SETS) {
                item->variation = set;
            }
        }
    }
}

void turok2_add_arena(Pack *pack, Cart *cart, const ArenaRow *row, Arenas *arenas)
{
    Archive archive = turok2_archive(pack->source, row->archive);
    NEED(!strcmp(archive.name, row->name), "level %zu is named %s and not %s", row->archive, archive.name, row->name);
    double metres = arena_metres(row);
    check_rows(&archive, cart, row->id, metres);
    Starts starts = turok2_starts(pack->source, row->scene, row->archive);
    Json *surfaces, *sources = json_list(), *own = json_list();
    Triangles solid = ground_walked(&archive, row->pit, metres, &surfaces);
    PlacedObjects placed = stand(&archive, cart, metres, &solid);
    ground_add_drawn(&solid, &placed, &cart->pictures, row->pit);
    const char *base = text("levels/%s/%s", pack->id, row->id), *path = text("%s/level.json", base);
    Json *lifts = lifts_add(pack, cart, base, &archive, metres, &placed, &solid);
    ground_sink(&solid, surfaces);
    extras_add(cart, row, &archive, surfaces, &placed, &solid);
    choose_set(&placed, &cart->pictures, row->set);
    Ints objects = {0};
    for (size_t i = 0; i < placed.count; i++) {
        PUSH(&objects, placed.items[i].object);
    }
    ints_unique(&objects);
    json_push(own, archive.source);
    json_push(own, cart->actor_source);
    json_push(own, starts.source);
    json_push(sources, archive.source);
    json_push(sources, cart->actor_source);
    for (size_t i = 0; i < objects.count; i++) {
        json_push(sources, cart_model(cart, objects.items[i])->source);
    }
    Json *document = level_document(row, base, &archive, &starts);
    json_set(document, "surfaces", surfaces);
    json_set(document, "lifts", lifts);
    json_set(document, "ladders", ground_ladders(&solid));
    pack_add(pack, text("%s/level.glb", base), level_glb(&placed, &cart->pictures), sources);
    pack_add(pack, text("%s/collision.bin", base), collision_write_triangles(&solid), sources);
    pack_add(pack, path, json_write(document, false), own);
    PUSH(arenas, (Arena){.id = row->id, .title = row->title, .level = path});
}
