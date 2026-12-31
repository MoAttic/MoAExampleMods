/* The Turok 3 arenas: all 25 levels that the game made for its own matches, the archives 100 to 124.
 *
 * A thing that an archive holds twice at the same place stands in the arena once. An arena of the game has no moving part, so a
 * platform stands still, drawn and solid, where it rests. Scenery that the game hides is solid and not drawn. The faces of a liquid are
 * drawn and not solid, since the nav links of the game go through them. */
#include <math.h>

#include "core/level_view.h"
#include "core/number.h"
#include "games/turok3/turok3.h"

const ArenaRow TUROK3_ARENAS[ARENA_ROWS] = {
    {"basin", "Basin", 101, 0},
    {"circle", "The Perfect Circle", 102, 0},
    {"humper", "Humper", 103, 780},
    {"over-under", "Over and Under", 121, 0},
    {"spasm", "Spasm", 110, 0},
    {"icu", "ICU", 114, 781},
    {"ladders", "Ladders & Ledges", 107, 0},
    {"overlook", "Overlook", 112, 0},
    {"where", "Where Are You?", 106, 0},
    {"springboard", "Springboard", 104, 0},
    {"giblet", "Giblet", 105, 0},
    {"weasel", "Pop The Weasel", 120, 0},
    {"keep", "Metal Keep", 122, 0},
    {"altar", "The Altar", 109, 0},
    {"walls", "Paint The Walls", 119, 0},
    {"baron", "Baron's Grounds", 108, 0},
    {"who", "Who Is It?", 118, 0},
    {"shipping", "Shipping & Receiving", 116, 0},
    {"jump", "Jump For It", 117, 0},
    {"above-below", "As Above So Below", 100, 0},
    {"rim", "The Outer Rim", 111, 0},
    {"pool", "Pool Party", 113, 2294},
    {"catwalks", "The Catwalks", 115, 0},
    {"tier-drop", "Tier Drop", 124, 0},
    {"watervator", "Watervator", 123, 10},
};
static const double HOLDING = 0.9; /* of the scenery rows that draw, at least this share holds its mesh, else the rows are misread */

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

/* The source points of an archive with their links. A link to a point that does not exist is left out. */
static Json *nav_graph(const Archive *archive, double metres)
{
    Json *points = json_list(), *links = json_list();
    int count = (int)archive->point_count;
    for (int i = 0; i < count; i++) {
        json_push(points, rounded_vec(level_metres(archive->points[i], metres)));
    }
    for (size_t i = 0; i < archive->link_count; i++) {
        NavPointLink link = archive->links[i];
        if (link.from < count && link.to < count) {
            Json *row = json_list();
            json_push(row, json_int(link.from));
            json_push(row, json_int(link.to));
            json_push(row, json_int(link.kind));
            json_push(links, row);
        }
    }
    return JSON_NEW({"points", points}, {"links", links});
}

/* Whether a triangle faces up by more than a part, and its area twice. */
static bool faces_up(const Triangle *triangle, double part, double *area)
{
    Vec across = triangle_normal(triangle->corner);
    *area = vec_length(across);
    return *area > 0 && across.v[1] / *area > part;
}

/* The arena under construction, from the rows of its archive. */
typedef struct {
    Pack *pack;
    const ArenaRow *row;
    const char *base;
    const Ints *grey; /* the numbers of the grey pictures */
    Actors actors;
    Things scenery, instances, pickups;
    Ints objects; /* the numbers of the models that were read */
    struct {
        SolidModel *items;
        size_t count, room;
    } models;
    PlacedObjects placed;
    Triangles walls;
    Doubles liquids; /* the heights of the level faces of the liquid */
    Json *starts;
} JoinedArena;

static bool draws_liquid(const ArenaRow *row, int object)
{
    return row->liquid && row->liquid == object;
}

static const SolidModel *model_of(JoinedArena *arena, int object)
{
    int held = ints_index(&arena->objects, object);
    if (held < 0) {
        held = (int)arena->objects.count;
        PUSH(&arena->objects, object);
        SolidModel model = solid_model_read(arena->pack->source, object, arena->grey);
        for (size_t i = 0; i < model.model.batches.count && !draws_liquid(arena->row, object); i++) {
            model.model.batches.items[i].blend = false; /* a level draws every batch, with its holes */
        }
        PUSH(&arena->models, model);
    }
    return &arena->models.items[held];
}

static Triangle placed_triangle(const Matrix *matrix, const Vec *corner, int surface)
{
    return (Triangle){{matrix_apply(matrix, corner[0]), matrix_apply(matrix, corner[1]), matrix_apply(matrix, corner[2])}, surface};
}

static void add_scenery(JoinedArena *arena)
{
    size_t drawing = 0, holding = 0;
    double size;
    for (size_t i = 0; i < arena->scenery.count; i++) {
        const Thing *thing = &arena->scenery.items[i];
        const SolidModel *model = model_of(arena, thing->object);
        Matrix matrix = level_placement(thing->at, thing->scale, thing->turn, TUROK3_METRES);
        drawing += model->model.batches.count > 0;
        holding += level_holds(&matrix, thing->bounds, 3, &model->model.batches, TUROK3_METRES);
        if (model->model.batches.count && !actor_at(&arena->actors, thing->actor).hidden) {
            int variation = actor_variation(&arena->actors, thing->actor);
            PUSH(&arena->placed, (PlacedObject){thing->object, variation, matrix, model->model.batches});
        }
        for (size_t k = 0; k < model->solid.count; k++) {
            Triangle wall = placed_triangle(&matrix, model->solid.items[k].corner, model->solid.items[k].surface);
            if (draws_liquid(arena->row, thing->object)) {
                if (faces_up(&wall, 0.99, &size)) {
                    PUSH(&arena->liquids, wall.corner[0].v[1]);
                }
                continue;
            }
            PUSH(&arena->walls, wall);
        }
    }
    NEED((double)holding >= HOLDING * (double)drawing, "only %zu of %zu scenery rows hold their mesh", holding, drawing);
}

static void add_platform(JoinedArena *arena, const Thing *thing)
{
    const SolidModel *model = model_of(arena, thing->object);
    Matrix matrix = level_placement(thing->at, thing->scale, yaw_quat(thing->yaw), TUROK3_METRES);
    for (size_t b = 0; b < model->model.batches.count; b++) {
        const Batch *batch = &model->model.batches.items[b];
        for (size_t f = 0; f < batch->faces.count; f++) {
            const int *corner = batch->faces.items[f].corner;
            Vec at[3] = {batch->corners[corner[0]].position, batch->corners[corner[1]].position, batch->corners[corner[2]].position};
            PUSH(&arena->walls, placed_triangle(&matrix, at, SURFACE_GROUND));
        }
    }
    PUSH(&arena->placed, ((PlacedObject){thing->object, actor_variation(&arena->actors, thing->actor), matrix, model->model.batches}));
}

static Json *place_of(const Thing *thing, double metres) { return rounded_vec(level_metres(thing->at, metres)); }

static void add_instances(JoinedArena *arena)
{
    for (size_t i = 0; i < arena->instances.count; i++) {
        const Thing *thing = &arena->instances.items[i];
        Actor actor = actor_at(&arena->actors, thing->actor);
        if (actor.type == ACTOR_PLAYER) {
            json_push(arena->starts, JSON_NEW({"source", json_int((int64_t)i)}, {"position", place_of(thing, TUROK3_METRES)},
                                              {"yaw", json_float(level_heading(thing->yaw))}));
        }
        if (actor.type == ACTOR_PLATFORM && (actor.rise != 0 || actor.slide != 0)) {
            add_platform(arena, thing);
        }
    }
}

static Json *thing_rows(const Things *things, bool pickups, double metres)
{
    Json *out = json_list();
    for (size_t i = 0; i < things->count; i++) {
        const Thing *thing = &things->items[i];
        const double *scale = thing->scale.v;
        Json *row = JSON_NEW({"object", json_int(thing->object)}, {"actor", json_int(thing->actor)},
                             {"position", place_of(thing, metres)});
        if (pickups) {
            json_set(row, "radius", json_float(rounded(thing->radius * metres, 4)));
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

static void add_arena(Pack *pack, const ArenaRow *row, const Ints *grey, Arenas *arenas)
{
    JoinedArena arena = {.pack = pack, .row = row, .grey = grey, .base = text("levels/%s/%s", pack->id, row->id),
                         .actors = actors_read(pack->source), .starts = json_list()};
    Archive archive = turok3_archive(pack->source, row->archive);
    Json *sources = json_list(), *surfaces = json_list();
    join(&arena.scenery, &archive.scenery);
    join(&arena.instances, &archive.instances);
    join(&arena.pickups, &archive.pickups);
    json_push(sources, archive.source);
    json_push(sources, arena.actors.source);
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
    json_push(surfaces, JSON_NEW({"solid", json_bool(true)}));
    ease_ramps(&arena.walls);
    liquid_mark(&arena.walls, &archive.pools, &arena.liquids, TUROK3_METRES, surfaces);
    const char *path = text("%s/level.json", arena.base), *geometry = text("%s/level.glb", arena.base);
    const char *collision = text("%s/collision.bin", arena.base);
    Json *document = JSON_NEW({"schema", json_text("motech.level/1")}, {"name", json_text(row->id)}, {"geometry", json_text(geometry)},
                              {"collision", json_text(collision)}, {"surfaces", surfaces}, {"starts", arena.starts},
                              {"instances", thing_rows(&arena.instances, false, TUROK3_METRES)},
                              {"pickups", thing_rows(&arena.pickups, true, TUROK3_METRES)},
                              {"nav", nav_graph(&archive, TUROK3_METRES)});
    pack_add(pack, geometry, level_glb(&arena.placed, &pictures), sources);
    pack_add(pack, collision, collision_write_triangles(&arena.walls), sources);
    pack_add(pack, path, json_write(document, false), sources);
    const char *view = level_view_path(pack->id, row->id);
    Json *own = json_list(); /* the manifest has no room for the row of each model again */
    json_push(own, archive.source);
    json_push(own, arena.actors.source);
    pack_add(pack, view, level_view(&arena.placed, &pictures, &arena.walls), own);
    PUSH(arenas, (Arena){.id = row->id, .title = row->title, .level = path, .portrait = view});
}

void turok3_add_arenas(Pack *pack, Arenas *arenas)
{
    Ints grey = grey_pictures(pack->source);
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        add_arena(pack, &TUROK3_ARENAS[i], &grey, arenas);
    }
}
