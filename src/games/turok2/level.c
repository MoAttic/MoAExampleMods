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

static bool looks_up(const Archive *archive, const int corner[static 3])
{
    return triangle_normal((Vec[]){archive->points[corner[0]], archive->points[corner[1]], archive->points[corner[2]]}).v[1] > 0;
}

/* Gives a triangle and the one beside it their other diagonal, where both then look up. Their links stay, for both lie in one floor. */
static bool turn_diagonal(Archive *archive, Walked *walked)
{
    for (int i = 0; i < 9; i++) {
        int link = walked->neighbour[i / 3], *own = walked->corner, last = own[i % 3], from = own[(i + 1) % 3], to = own[(i + 2) % 3];
        Walked *beside = link == OPEN_EDGE ? walked : &archive->triangles[link];
        for (int k = 0; k < 3 && beside != walked && beside->region == walked->region && beside->flags == walked->flags; k++) {
            int far = beside->corner[k], one[] = {last, from, far}, two[] = {last, far, to};
            bool shares = beside->corner[(k + 1) % 3] == to && beside->corner[(k + 2) % 3] == from;
            if (shares && looks_up(archive, one) && looks_up(archive, two)) {
                memcpy(walked->corner, one, sizeof one);
                memcpy(beside->corner, two, sizeof two);
                return true;
            }
        }
    }
    return false;
}

/* The z of the level turns over, and the move with it. A floor that a move folds over would lie twice over one place. The game takes two
 * pieces of water like that for a broken level and does not start, so the floor takes its other diagonal or the move is refused. */
static void move_corners(Archive *archive, const ArenaRow *row)
{
    bool *floor = mem(archive->triangle_count, sizeof *floor);
    for (size_t i = 0; i < archive->triangle_count; i++) {
        floor[i] = looks_up(archive, archive->triangles[i].corner);
    }
    for (size_t i = 0; i < row->move_count; i++) {
        const CornerMove *move = &row->moves[i];
        NEED((size_t)move->corner < archive->point_count, "%s has no corner %d to move", row->name, move->corner);
        Vec *corner = &archive->points[move->corner];
        *corner = vec_add(*corner, level_metres(move->by, 1 / arena_metres(row)));
    }
    for (size_t i = 0; i < archive->triangle_count; i++) {
        NEED(!floor[i] || looks_up(archive, archive->triangles[i].corner) || turn_diagonal(archive, &archive->triangles[i]),
             "%s: a moved corner folds the floor triangle %zu over", row->name, i);
    }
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

/* The players that stand in a story level. */
static Starts own_starts(const Archive *archive, const Cart *cart)
{
    Starts out = {0};
    for (size_t i = 0; i < archive->instances.count; i++) {
        const Thing *thing = &archive->instances.items[i];
        if (cart_actor(cart, thing->actor) == ACTOR_PLAYER) {
            PUSH(&out, (Start){(int)i, thing->at, thing->yaw * M_PI / 32767});
        }
    }
    return out;
}

void turok2_add_arena(Pack *pack, Cart *cart, const ArenaRow *row, Arenas *arenas)
{
    Archive archive = turok2_archive(pack->source, row->archive);
    NEED(!strcmp(archive.name, row->name), "level %zu is named %s and not %s", row->archive, archive.name, row->name);
    double metres = arena_metres(row);
    check_rows(&archive, cart, row->id, metres);
    move_corners(&archive, row);
    NEED(!row->start || !row->scene, "%s: a match starts at its warp table, not at a pickup", row->id);
    Starts starts = row->scene   ? turok2_starts(pack->source, row->scene, row->archive)
                    : row->start ? ground_pickup_start(&archive, *row->start)
                                 : own_starts(&archive, cart);
    Json *surfaces, *sources = json_list(), *own = json_list();
    Triangles solid = ground_walked(&archive, &starts, row->pit, metres, &surfaces);
    ground_add_covers(&solid, &archive, row);
    PlacedObjects placed = stand(&archive, cart, metres, &solid);
    ground_add_drawn(&solid, &placed, &cart->pictures, row->scene != 0, row->pit);
    const char *base = text("levels/%s/%s", pack->id, row->id), *path = text("%s/level.json", base);
    Json *lifts = lifts_add(pack, cart, base, &archive, metres, &placed, &solid);
    ground_sink(&solid, surfaces);
    extras_add(cart, row, &archive, surfaces, &placed, &solid);
    if (row->scene) {
        choose_set(&placed, &cart->pictures, row->set);
    }
    Ints objects = {0};
    for (size_t i = 0; i < placed.count; i++) {
        PUSH(&objects, placed.items[i].object);
    }
    ints_unique(&objects);
    json_push(own, archive.source);
    json_push(own, cart->actor_source);
    if (starts.source) {
        json_push(own, starts.source);
    }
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
