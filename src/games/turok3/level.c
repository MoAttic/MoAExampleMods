/* Turok 3 Chapter 2, archives 18 and 19 joined in their shared frame: the Frag arena c2 with its lift.
 *
 * Scenery, instances and pickups that both archives hold at the same place stand in the arena once. A platform is a lift only when the
 * scenery has a floor beside it at both stops. Any other stands still, solid, where it rests. Scenery that the game hides is solid and not
 * drawn. */
#include <math.h>

#include "core/ladder.h"
#include "core/number.h"
#include "games/turok3/turok3.h"

const int TUROK3_ARCHIVES[ARCHIVE_COUNT] = {18, 19};
static const double FITTING = 0.9; /* of the scenery rows, at least this share fills its stored bounds, else the rows are misread */
static const double STEP = 0.6144; /* metres that the game steps up or down */
static const double BESIDE = 1;    /* metres outside the footprint of a lift where its floors are looked for */

/* Each archive ends the corridor that both hold with a slab of its own. In the joined arena that end is no end, so these two scenery rows
 * are left out. Each is named by its archive, its object and its place in source units. */
static const struct {
    int archive, object;
    double at[3];
} SEAM[] = {{18, 808, {8517.12, 145.92, 1968.64}}, {19, 13, {8502.51, 122.88, 1974.73}}};

static bool same_thing(const Thing *a, const Thing *b)
{
    bool out = a->object == b->object && a->actor == b->actor && a->yaw == b->yaw && a->radius == b->radius;
    for (int k = 0; k < 6; k++) {
        out = out && a->bounds[k] == b->bounds[k] && (k > 3 || a->turn.v[k] == b->turn.v[k]) &&
              (k > 2 || (a->at.v[k] == b->at.v[k] && a->scale.v[k] == b->scale.v[k]));
    }
    return out;
}

static bool holds(const Things *list, const Thing *thing)
{
    for (size_t i = 0; i < list->count; i++) {
        if (same_thing(&list->items[i], thing)) {
            return true;
        }
    }
    return false;
}

static void join(Things *out, const Things *more)
{
    for (size_t i = 0; i < more->count; i++) {
        if (!holds(out, &more->items[i])) {
            PUSH(out, more->items[i]);
        }
    }
}

/* The rows that SEAM names. Each must stand exactly once in its archive. */
static Things seam_rows(const Archive *archives)
{
    Things out = {0};
    for (size_t s = 0; s < COUNT(SEAM); s++) {
        size_t before = out.count;
        for (size_t a = 0; a < ARCHIVE_COUNT; a++) {
            for (size_t i = 0; TUROK3_ARCHIVES[a] == SEAM[s].archive && i < archives[a].scenery.count; i++) {
                const Thing *thing = &archives[a].scenery.items[i];
                const double *at = thing->at.v;
                if (thing->object == SEAM[s].object && rounded(at[0], 2) == SEAM[s].at[0] && rounded(at[1], 2) == SEAM[s].at[1] &&
                    rounded(at[2], 2) == SEAM[s].at[2]) {
                    PUSH(&out, *thing);
                }
            }
        }
        NEED(out.count == before + 1, "the seam finds object %d of archive %d %zu times and not once", SEAM[s].object,
             SEAM[s].archive, out.count - before);
    }
    return out;
}

/* The source points of all archives with their links. A link to a point that does not exist is left out. */
static Json *nav_graph(const Archive *archives)
{
    Json *points = json_list(), *links = json_list();
    for (size_t a = 0; a < ARCHIVE_COUNT; a++) {
        int base = (int)points->count, count = (int)archives[a].point_count;
        for (int i = 0; i < count; i++) {
            json_push(points, rounded_vec(level_metres(archives[a].points[i], TUROK3_METRES)));
        }
        for (size_t i = 0; i < archives[a].link_count; i++) {
            NavPointLink link = archives[a].links[i];
            if (link.from < count && link.to < count) {
                Json *row = json_list();
                json_push(row, json_int(base + link.from));
                json_push(row, json_int(base + link.to));
                json_push(row, json_int(link.kind));
                json_push(links, row);
            }
        }
    }
    return JSON_NEW({"points", points}, {"links", links});
}

/* Whether a floor within one step of a height lies beside the footprint of a lift. */
static bool floor_beside(const Triangles *floors, const Triangles *lift, double height)
{
    enum { SIDES = 20 };
    double low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY};
    for (size_t i = 0; i < 6 * lift->count; i++) {
        double value = lift->items[i / 6].corner[i / 2 % 3].v[i % 2 ? 2 : 0];
        low[i % 2] = fmin(low[i % 2], value);
        high[i % 2] = fmax(high[i % 2], value);
    }
    for (int k = 0; k < 2; k++) {
        low[k] -= BESIDE;
        high[k] += BESIDE;
    }
    for (int i = 0; i <= SIDES; i++) {
        double x = low[0] + i * (high[0] - low[0]) / SIDES, z = low[1] + i * (high[1] - low[1]) / SIDES;
        const double ring[4][2] = {{x, low[1]}, {x, high[1]}, {low[0], z}, {high[0], z}};
        for (size_t t = 0; t < 4 * floors->count; t++) {
            double found;
            if (triangle_over(floors->items[t / 4].corner, ring[t % 4][0], ring[t % 4][1], 1e-4, &found) &&
                fabs(found - height) <= STEP) {
                return true;
            }
        }
    }
    return false;
}

/* Whether a triangle faces up by more than a part, and its area twice. */
static bool faces_up(const Triangle *triangle, double part, double *area)
{
    Vec across = triangle_normal(triangle->corner);
    *area = vec_length(across);
    return *area > 0 && across.v[1] / *area > part;
}

static double middle_height(const Triangle *t)
{
    return rounded(total((double[]){t->corner[0].v[1], t->corner[1].v[1], t->corner[2].v[1]}, 3) / 3, 2);
}

/* The middle of the top of a lift: the highest level with at least half the area of the largest level that faces up. */
static Vec deck_of(const Triangles *lift)
{
    double largest = 0, top = -INFINITY, low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY}, size;
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < lift->count; i++) {
            if (!faces_up(&lift->items[i], 0.9, &size)) {
                continue;
            }
            double height = middle_height(&lift->items[i]);
            Doubles areas = {0};
            for (size_t k = 0; k < lift->count; k++) {
                if (faces_up(&lift->items[k], 0.9, &size) && middle_height(&lift->items[k]) == height) {
                    PUSH(&areas, size / 2);
                }
            }
            double area = total(areas.items, areas.count);
            largest = pass ? largest : fmax(largest, area);
            top = pass && area >= largest / 2 ? fmax(top, height) : top;
        }
    }
    NEED(top > -INFINITY, "a lift has no face to stand on");
    for (size_t i = 0; i < 6 * lift->count; i++) {
        const Triangle *t = &lift->items[i / 6];
        if (faces_up(t, 0.9, &size) && middle_height(t) == top) {
            double value = t->corner[i / 2 % 3].v[i % 2 ? 2 : 0];
            low[i % 2] = fmin(low[i % 2], value);
            high[i % 2] = fmax(high[i % 2], value);
        }
    }
    return (Vec){{(low[0] + high[0]) / 2, top, (low[1] + high[1]) / 2}};
}

/* The arena under construction, from the rows of all its archives. */
typedef struct {
    Pack *pack;
    const char *base;
    Actors actors;
    Things scenery, instances, pickups;
    Ints objects; /* the numbers of the models that were read */
    struct {
        SolidModel *items;
        size_t count, room;
    } models;
    PlacedObjects placed;
    Triangles walls, floors; /* floors are of the scenery, before any platform */
    Json *starts, *lifts;
} JoinedArena;

static const SolidModel *model_of(JoinedArena *arena, int object)
{
    int held = ints_index(&arena->objects, object);
    if (held < 0) {
        held = (int)arena->objects.count;
        PUSH(&arena->objects, object);
        PUSH(&arena->models, solid_model_read(arena->pack->source, object));
    }
    return &arena->models.items[held];
}

static Triangle placed_triangle(const Matrix *matrix, const Vec *corner, int surface)
{
    return (Triangle){{matrix_apply(matrix, corner[0]), matrix_apply(matrix, corner[1]), matrix_apply(matrix, corner[2])}, surface};
}

static void add_scenery(JoinedArena *arena)
{
    size_t fitting = 0;
    double size;
    for (size_t i = 0; i < arena->scenery.count; i++) {
        const Thing *thing = &arena->scenery.items[i];
        const SolidModel *model = model_of(arena, thing->object);
        Matrix matrix = level_placement(thing->at, thing->scale, thing->turn, TUROK3_METRES);
        fitting += level_fits(&matrix, thing->bounds, 3, &model->model.batches, TUROK3_METRES);
        if (model->model.batches.count && !actor_at(&arena->actors, thing->actor).hidden) {
            int variation = actor_variation(&arena->actors, thing->actor);
            PUSH(&arena->placed, (PlacedObject){thing->object, variation, matrix, model->model.batches, nullptr});
        }
        for (size_t k = 0; k < model->solid.count; k++) {
            Triangle wall = placed_triangle(&matrix, model->solid.items[k].corner, model->solid.items[k].surface);
            PUSH(&arena->walls, wall);
            if (faces_up(&wall, 0.7, &size)) {
                PUSH(&arena->floors, wall);
            }
        }
    }
    NEED((double)fitting >= FITTING * (double)arena->scenery.count, "only %zu of %zu scenery rows fill their bounds", fitting,
         arena->scenery.count);
}

static void add_platform(JoinedArena *arena, size_t number, const Actor *actor)
{
    const Thing *thing = &arena->instances.items[number];
    NEED(actor->slide == 0 && actor->seconds > 0, "instance %zu is a platform that does not only rise or sink in a known time", number);
    const SolidModel *model = model_of(arena, thing->object);
    Matrix matrix = level_placement(thing->at, thing->scale, yaw_quat(thing->yaw), TUROK3_METRES);
    Triangles lift = {0};
    for (size_t b = 0; b < model->model.batches.count; b++) {
        const Batch *batch = &model->model.batches.items[b];
        for (size_t f = 0; f < batch->faces.count; f++) {
            const int *corner = batch->faces.items[f].corner;
            Vec at[3] = {batch->corners[corner[0]].position, batch->corners[corner[1]].position, batch->corners[corner[2]].position};
            PUSH(&lift, placed_triangle(&matrix, at, 0));
        }
    }
    Vec deck = deck_of(&lift);
    double travel = actor->rise * TUROK3_METRES;
    PlacedObject placed = {thing->object, actor_variation(&arena->actors, thing->actor), matrix, model->model.batches, nullptr};
    if (!floor_beside(&arena->floors, &lift, deck.v[1]) || !floor_beside(&arena->floors, &lift, deck.v[1] + travel)) {
        /* A fighter who rides it has nowhere to get off, so it stays at its place of rest as scenery. */
        PUSH(&arena->placed, placed);
        for (size_t i = 0; i < lift.count; i++) {
            PUSH(&arena->walls, lift.items[i]);
        }
        return;
    }
    placed.node = text("lift%d", thing->object);
    for (size_t i = 0; i < arena->lifts->count; i++) {
        NEED(strcmp(json_get_text(arena->lifts->items[i], "node"), placed.node), "two lifts draw object %d and would share a name",
             thing->object);
    }
    PUSH(&arena->placed, placed);
    const char *collision = text("%s/%s.bin", arena->base, placed.node);
    pack_add_from(arena->pack, collision, collision_write_triangles(&lift), model->model.source);
    Json *stops = json_list();
    json_push(stops, rounded_vec(deck));
    json_push(stops, rounded_vec((Vec){{deck.v[0], deck.v[1] + travel, deck.v[2]}}));
    json_push(arena->lifts,
              JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)}, {"instance", json_int((int64_t)number)},
                       {"node", json_text(placed.node)}, {"collision", json_text(collision)}, {"stops", stops},
                       {"speed", json_float(rounded(fabs(travel) / actor->seconds, 4))},
                       {"rest", json_floats((double[]){rounded(actor->delays[0], 4), rounded(actor->delays[1], 4)}, 2)}));
}

static Json *place_of(const Thing *thing) { return rounded_vec(level_metres(thing->at, TUROK3_METRES)); }

static void add_instances(JoinedArena *arena)
{
    for (size_t i = 0; i < arena->instances.count; i++) {
        const Thing *thing = &arena->instances.items[i];
        Actor actor = actor_at(&arena->actors, thing->actor);
        if (actor.type == ACTOR_PLAYER) {
            json_push(arena->starts, JSON_NEW({"source", json_int((int64_t)i)}, {"position", place_of(thing)},
                                              {"yaw", json_float(level_heading(thing->yaw))}));
        }
        if (actor.type == ACTOR_PLATFORM && (actor.rise != 0 || actor.slide != 0)) {
            add_platform(arena, i, &actor);
        }
    }
}

static Json *thing_rows(const Things *things, bool pickups)
{
    Json *out = json_list();
    for (size_t i = 0; i < things->count; i++) {
        const Thing *thing = &things->items[i];
        const double *scale = thing->scale.v;
        Json *row = JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)}, {"position", place_of(thing)});
        if (pickups) {
            json_set(row, "radius", json_float(rounded(thing->radius * TUROK3_METRES, 4)));
        } else {
            json_set(row, "scale", json_floats((double[]){rounded(scale[0], 5), rounded(scale[1], 5), rounded(scale[2], 5)}, 3));
        }
        json_push(out, row);
    }
    return out;
}

static LevelPictures add_pictures(const JoinedArena *arena)
{
    LevelPictures out = {.pack = arena->pack, .bank = layout_bank(&TUROK3, arena->pack->source, "pictures"),
                         .slot = (int64_t)layout_slot(&TUROK3, "pictures")};
    for (size_t i = 0; i < arena->placed.count; i++) {
        for (size_t b = 0; b < arena->placed.items[i].batches.count; b++) {
            (void)level_picture_add(&out, &arena->placed.items[i].batches.items[b]);
        }
    }
    return out;
}

void turok3_add_arena(Pack *pack, Arenas *arenas)
{
    Archive archives[ARCHIVE_COUNT];
    const char *id = "c2";
    JoinedArena arena = {.pack = pack, .base = text("levels/%s/%s", pack->id, id), .actors = actors_read(pack->source),
                         .starts = json_list(), .lifts = json_list()};
    Json *sources = json_list(), *own = json_list(), *surfaces = json_list();
    Things all = {0};
    for (size_t i = 0; i < ARCHIVE_COUNT; i++) {
        archives[i] = turok3_archive(pack->source, TUROK3_ARCHIVES[i]);
        join(&all, &archives[i].scenery);
        join(&arena.instances, &archives[i].instances);
        join(&arena.pickups, &archives[i].pickups);
        json_push(sources, archives[i].source);
    }
    json_push(sources, arena.actors.source);
    Things sealed = seam_rows(archives);
    for (size_t i = 0; i < all.count; i++) {
        if (!holds(&sealed, &all.items[i])) {
            PUSH(&arena.scenery, all.items[i]);
        }
    }
    add_scenery(&arena);
    add_instances(&arena);
    LevelPictures pictures = add_pictures(&arena);
    Ints objects = {0};
    for (size_t i = 0; i < arena.objects.count; i++) {
        PUSH(&objects, arena.objects.items[i]);
    }
    ints_unique(&objects);
    for (size_t i = 0; i < objects.count; i++) {
        json_push(sources, model_of(&arena, objects.items[i])->model.source);
    }
    for (size_t i = 0; i < sources->count; i++) {
        json_push(own, sources->items[i]);
    }
    for (int i = 0; i < SURFACES; i++) {
        json_push(surfaces, i == SURFACE_CLIMB ? JSON_NEW({"solid", json_bool(true)}, {"climb", json_bool(true)})
                                               : JSON_NEW({"solid", json_bool(true)}));
    }
    const char *path = text("%s/level.json", arena.base), *geometry = text("%s/level.glb", arena.base);
    const char *collision = text("%s/collision.bin", arena.base);
    Json *document = JSON_NEW({"schema", json_text("motech.level/1")}, {"name", json_text(id)}, {"geometry", json_text(geometry)},
                              {"collision", json_text(collision)}, {"surfaces", surfaces}, {"starts", arena.starts},
                              {"instances", thing_rows(&arena.instances, false)}, {"pickups", thing_rows(&arena.pickups, true)},
                              {"lifts", arena.lifts}, {"ladders", ladder_rows(&arena.walls, SURFACE_CLIMB)},
                              {"nav", nav_graph(archives)});
    pack_add(pack, geometry, level_glb(&arena.placed, &pictures), sources);
    pack_add(pack, collision, collision_write_triangles(&arena.walls), sources);
    pack_add(pack, path, json_write(document, false), own);
    PUSH(arenas, (Arena){.id = id, .title = "Main Access and Silo 1", .level = path});
}
