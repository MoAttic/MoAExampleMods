/* The Turok 3 arenas: a part of the story, Chapter 2 with its archives 18 and 19 joined in their shared frame, all 25 levels that the game
 * made for its own matches, the archives 100 to 124, and 25 levels of the story, five of each chapter.
 *
 * Scenery, instances and pickups that both archives hold at the same place stand in the arena once. A platform is a lift only when the
 * scenery has a floor beside it at both stops. Any other stands still, solid, where it rests. Scenery that the game hides is solid and not
 * drawn. The faces of a liquid are drawn and not solid, since the nav links of the game go through them. A level of a match can throw a
 * fighter off a plate, and an arena has no such place, so there the plate stands as scenery. A platform that slides stands still too. An
 * arena with a cut holds only what stands inside its box. */
#include <math.h>

#include "core/number.h"
#include "games/turok3/turok3.h"

/* The parts of the story levels that are too large for a match. */
static const Cut CUT_UNEXPECTED_HELP = {{-82.5, 19.6}, {-86.0, 38.8}}, CUT_ALLEYS = {{137.0, 258.0}, {-44.0, 99.5}},
                 CUT_ANCIENT_ALTAR = {{-311.0, -171.0}, {-287.0, -175.0}}, CUT_TEMPLE = {{-125.6, 6.7}, {-108.0, 69.0}};

const ArenaRow TUROK3_ARENAS[ARENA_ROWS] = {
    {"c2", "Main Access and Silo 1", 2, {18, 19}, {0}, nullptr},
    {"basin", "Basin", 1, {101}, {0}, nullptr},
    {"circle", "The Perfect Circle", 1, {102}, {0}, nullptr},
    {"humper", "Humper", 1, {103}, {780}, nullptr},
    {"over-under", "Over and Under", 1, {121}, {0}, nullptr},
    {"spasm", "Spasm", 1, {110}, {0}, nullptr},
    {"icu", "ICU", 1, {114}, {781}, nullptr},
    {"ladders", "Ladders & Ledges", 1, {107}, {0}, nullptr},
    {"overlook", "Overlook", 1, {112}, {0}, nullptr},
    {"where", "Where Are You?", 1, {106}, {0}, nullptr},
    {"springboard", "Springboard", 1, {104}, {0}, nullptr},
    {"giblet", "Giblet", 1, {105}, {0}, nullptr},
    {"weasel", "Pop The Weasel", 1, {120}, {0}, nullptr},
    {"keep", "Metal Keep", 1, {122}, {0}, nullptr},
    {"altar", "The Altar", 1, {109}, {0}, nullptr},
    {"walls", "Paint The Walls", 1, {119}, {0}, nullptr},
    {"baron", "Baron's Grounds", 1, {108}, {0}, nullptr},
    {"who", "Who Is It?", 1, {118}, {0}, nullptr},
    {"shipping", "Shipping & Receiving", 1, {116}, {0}, nullptr},
    {"jump", "Jump For It", 1, {117}, {0}, nullptr},
    {"above-below", "As Above So Below", 1, {100}, {0}, nullptr},
    {"rim", "The Outer Rim", 1, {111}, {0}, nullptr},
    {"pool", "Pool Party", 1, {113}, {2294}, nullptr},
    {"catwalks", "The Catwalks", 1, {115}, {0}, nullptr},
    {"tier-drop", "Tier Drop", 1, {124}, {0}, nullptr},
    {"watervator", "Watervator", 1, {123}, {10}, nullptr},
    {"breach", "The Breach", 1, {0}, {0}, nullptr},
    {"hole-in-sky", "Hole In The Sky", 1, {13}, {0}, nullptr},
    {"streets", "City Streets", 1, {2}, {0}, nullptr},
    {"unexpected-help", "Unexpected Help", 1, {1}, {0}, &CUT_UNEXPECTED_HELP},
    {"alleys", "The Back Alleys", 1, {3}, {0}, &CUT_ALLEYS},
    {"silos", "Silos 2, 3 and 4", 1, {20}, {0}, nullptr},
    {"base", "The Military Base", 1, {14}, {0}, nullptr},
    {"observatory", "Undersea Observatory", 1, {29}, {0}, nullptr},
    {"hangar", "Hit The Lights", 1, {25}, {0}, nullptr},
    {"barracks", "The Barracks", 1, {27}, {1309}, nullptr},
    {"junkyard", "Lost Land Junkyard", 1, {31}, {0}, nullptr},
    {"dam", "The Dam", 1, {37}, {0}, nullptr},
    {"drain", "The Drain", 1, {34}, {0}, nullptr},
    {"lab", "The Lab", 1, {36}, {0}, nullptr},
    {"opisthor", "The Opisthor's Chamber", 1, {40}, {0}, nullptr},
    {"gate-oblivion", "Gate to Oblivion", 1, {49}, {0}, nullptr},
    {"final-gate", "Final Gate", 1, {47}, {0}, nullptr},
    {"ancient-altar", "Ancient Altar", 1, {43}, {0}, &CUT_ANCIENT_ALTAR},
    {"heart-fire", "Heart Of Fire", 1, {55}, {324}, nullptr},
    {"temple", "Temple of the Damned", 1, {48}, {296, 295}, &CUT_TEMPLE},
    {"grasp", "In The Grasp Of Oblivion", 1, {69}, {0}, nullptr},
    {"welcome", "Welcoming Committee", 1, {56}, {0}, nullptr},
    {"undershaft", "Undershaft Halls", 1, {68}, {0}, nullptr},
    {"ore", "Ore Transport", 1, {60}, {2145, 2144}, nullptr},
    {"drilling", "Drilling Sector", 1, {59}, {0}, nullptr},
};
/* Of the scenery rows, at least these shares lie inside their stored bounds and fill them, else the rows are misread. A turned object of
 * the story and one with an effect around it store a box wider than the mesh. */
static const double HELD = 0.9, FILLING = 0.6;
static const double STEP = 0.6144; /* metres that the game steps up or down */
static const double BESIDE = 1;    /* metres outside the footprint of a lift where its floors are looked for */

/* Each archive of c2 ends the corridor that both hold with a slab of its own. In the joined arena that end is no end, so these two scenery rows
 * are left out. Each is named by its archive, its object and its place in source units. */
static const struct {
    int archive, object;
    double at[3];
} SEAM[] = {{18, 808, {8517.12, 145.92, 1968.64}}, {19, 13, {8502.51, 122.88, 1974.73}}};

/* Lifts that the cartridge does not have. A fighter who drops through one of the two shafts of Jump For It comes back up by a teleporter,
 * and an arena has none. So each shaft gets the lift of the other matches, whose deck fills it. Places and rise are in source units. */
static const struct {
    int archive;
    double at[3], rise;
} ADDED[] = {{117, {3481.6, -128, -3020.8}, 742.4}, {117, {2867.2, -128, -358.4}, 742.4}};
enum { ADDED_OBJECT = 2293, ADDED_ACTOR = 1319 };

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

/* The rows that SEAM names in the archives of an arena. Each must stand exactly once in its archive. */
static Things seam_rows(const Archive *archives, const ArenaRow *row)
{
    Things out = {0};
    for (size_t s = 0; s < COUNT(SEAM); s++) {
        size_t before = out.count, wanted = 0;
        for (size_t a = 0; a < row->archive_count; a++) {
            wanted += row->archives[a] == SEAM[s].archive;
            for (size_t i = 0; row->archives[a] == SEAM[s].archive && i < archives[a].scenery.count; i++) {
                const Thing *thing = &archives[a].scenery.items[i];
                const double *at = thing->at.v;
                if (thing->object == SEAM[s].object && rounded(at[0], 2) == SEAM[s].at[0] && rounded(at[1], 2) == SEAM[s].at[1] &&
                    rounded(at[2], 2) == SEAM[s].at[2]) {
                    PUSH(&out, *thing);
                }
            }
        }
        NEED(out.count == before + wanted, "the seam finds object %d of archive %d %zu times and not once", SEAM[s].object,
             SEAM[s].archive, out.count - before);
    }
    return out;
}

/* Whether a place of the level lies in the arena. */
static bool inside(const Cut *cut, Vec at) { return !cut || cut_reaches(cut, at, at); }

/* The source points of all archives with their links. A link to a point that does not exist or lies outside the arena is left out. */
static Json *nav_graph(const Archive *archives, double metres, const Cut *cut)
{
    Json *points = json_list(), *links = json_list();
    for (size_t a = 0; a < MOST_ARCHIVES; a++) {
        int count = (int)archives[a].point_count, *number = mem((size_t)count, sizeof *number);
        for (int i = 0; i < count; i++) {
            Vec at = level_metres(archives[a].points[i], metres);
            number[i] = inside(cut, at) ? (int)points->count : -1;
            if (number[i] >= 0) {
                json_push(points, rounded_vec(at));
            }
        }
        for (size_t i = 0; i < archives[a].link_count; i++) {
            NavPointLink link = archives[a].links[i];
            if (link.from < count && link.to < count && number[link.from] >= 0 && number[link.to] >= 0) {
                Json *row = json_list();
                json_push(row, json_int(number[link.from]));
                json_push(row, json_int(number[link.to]));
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
    const ArenaRow *row;
    const char *base;
    double metres;    /* of a source unit */
    const Ints *grey; /* the numbers of the grey pictures */
    Actors actors;
    Things scenery, instances, pickups;
    Ints objects; /* the numbers of the models that were read */
    struct {
        SolidModel *items;
        size_t count, room;
    } models;
    PlacedObjects placed;
    Triangles walls, floors; /* floors are of the scenery, before any platform */
    Doubles liquids;         /* the heights of the level faces of the liquid */
    Json *starts, *lifts;
} JoinedArena;

static bool draws_liquid(const ArenaRow *row, int object)
{
    for (size_t i = 0; i < MOST_LIQUIDS && row->liquids[i]; i++) {
        if (row->liquids[i] == object) {
            return true;
        }
    }
    return false;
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

/* Whether a placed model reaches into the arena. */
static bool stands_inside(const Cut *cut, const SolidModel *model, const Matrix *matrix)
{
    Vec low = {{INFINITY, INFINITY, INFINITY}}, high = {{-INFINITY, -INFINITY, -INFINITY}};
    for (size_t b = 0; b < model->model.batches.count; b++) {
        const Batch *batch = &model->model.batches.items[b];
        for (size_t f = 0; f < 3 * batch->faces.count; f++) {
            Vec at = matrix_apply(matrix, batch->corners[batch->faces.items[f / 3].corner[f % 3]].position);
            for (int k = 0; k < 3; k++) {
                low.v[k] = fmin(low.v[k], at.v[k]);
                high.v[k] = fmax(high.v[k], at.v[k]);
            }
        }
    }
    for (size_t i = 0; i < 3 * model->solid.count; i++) {
        Vec at = matrix_apply(matrix, model->solid.items[i / 3].corner[i % 3]);
        for (int k = 0; k < 3; k++) {
            low.v[k] = fmin(low.v[k], at.v[k]);
            high.v[k] = fmax(high.v[k], at.v[k]);
        }
    }
    return !cut || cut_reaches(cut, low, high);
}

static void add_scenery(JoinedArena *arena)
{
    size_t held = 0, filling = 0;
    double size;
    for (size_t i = 0; i < arena->scenery.count; i++) {
        const Thing *thing = &arena->scenery.items[i];
        const SolidModel *model = model_of(arena, thing->object);
        Matrix matrix = level_placement(thing->at, thing->scale, thing->turn, arena->metres);
        held += level_holds(&matrix, thing->bounds, 3, &model->model.batches, arena->metres);
        filling += level_fits(&matrix, thing->bounds, 3, &model->model.batches, arena->metres);
        if (!stands_inside(arena->row->cut, model, &matrix)) {
            continue;
        }
        if (model->model.batches.count && !actor_at(&arena->actors, thing->actor).hidden) {
            int variation = actor_variation(&arena->actors, thing->actor);
            PUSH(&arena->placed, (PlacedObject){thing->object, variation, matrix, model->model.batches, nullptr});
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
            if (faces_up(&wall, 0.7, &size)) {
                PUSH(&arena->floors, wall);
            }
        }
    }
    size_t rows = arena->scenery.count;
    NEED((double)held >= HELD * (double)rows && (double)filling >= FILLING * (double)rows,
         "of %zu scenery rows only %zu lie inside their bounds and %zu fill them", rows, held, filling);
}

static void add_platform(JoinedArena *arena, size_t number, const Actor *actor)
{
    const Thing *thing = &arena->instances.items[number];
    bool rises = actor->slide == 0; /* a lift of the game only rises or sinks */
    NEED(!rises || actor->seconds > 0, "instance %zu is a platform that does not move in a known time", number);
    const SolidModel *model = model_of(arena, thing->object);
    Matrix matrix = level_placement(thing->at, thing->scale, yaw_quat(thing->yaw), arena->metres);
    Triangles lift = {0};
    for (size_t b = 0; b < model->model.batches.count; b++) {
        const Batch *batch = &model->model.batches.items[b];
        for (size_t f = 0; f < batch->faces.count; f++) {
            const int *corner = batch->faces.items[f].corner;
            Vec at[3] = {batch->corners[corner[0]].position, batch->corners[corner[1]].position, batch->corners[corner[2]].position};
            PUSH(&lift, placed_triangle(&matrix, at, 0));
        }
    }
    Vec deck = rises ? deck_of(&lift) : (Vec){0};
    double travel = actor->rise * arena->metres;
    PlacedObject placed = {thing->object, actor_variation(&arena->actors, thing->actor), matrix, model->model.batches, nullptr};
    if (!rises || !floor_beside(&arena->floors, &lift, deck.v[1]) || !floor_beside(&arena->floors, &lift, deck.v[1] + travel)) {
        /* It slides, or a fighter who rides it has nowhere to get off, so it stays at its place of rest as scenery. */
        PUSH(&arena->placed, placed);
        for (size_t i = 0; i < lift.count; i++) {
            PUSH(&arena->walls, lift.items[i]);
        }
        return;
    }
    placed.node = text("lift%zu", number); /* the lifts of an arena may share one object */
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

static Json *place_of(const Thing *thing, double metres) { return rounded_vec(level_metres(thing->at, metres)); }

/* Leaves out the things that stand outside the arena. */
static void keep_inside(Things *things, const Cut *cut, double metres)
{
    size_t kept = 0;
    for (size_t i = 0; i < things->count; i++) {
        if (inside(cut, level_metres(things->items[i].at, metres))) {
            things->items[kept++] = things->items[i];
        }
    }
    things->count = kept;
}

static void add_instances(JoinedArena *arena)
{
    for (size_t i = 0; i < arena->instances.count; i++) {
        const Thing *thing = &arena->instances.items[i];
        Actor actor = actor_at(&arena->actors, thing->actor);
        if (actor.type == ACTOR_PLAYER) {
            json_push(arena->starts, JSON_NEW({"source", json_int((int64_t)i)}, {"position", place_of(thing, arena->metres)},
                                              {"yaw", json_float(level_heading(thing->yaw))}));
        }
        if (actor.type == ACTOR_PLATFORM && (actor.rise != 0 || actor.slide != 0)) {
            add_platform(arena, i, &actor);
        }
    }
}

static void add_lifts(JoinedArena *arena)
{
    for (size_t i = 0; i < COUNT(ADDED); i++) {
        if (ADDED[i].archive != arena->row->archives[0]) {
            continue;
        }
        const double *at = ADDED[i].at;
        Actor actor = actor_at(&arena->actors, ADDED_ACTOR);
        actor.rise = ADDED[i].rise;
        Thing lift = {.object = ADDED_OBJECT, .actor = ADDED_ACTOR, .at = {{at[0], at[1], at[2]}}, .scale = {{0.5, 1 / 3.0, 0.5}}};
        PUSH(&arena->instances, lift);
        add_platform(arena, arena->instances.count - 1, &actor);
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
    Archive archives[MOST_ARCHIVES] = {0};
    JoinedArena arena = {.pack = pack, .row = row, .grey = grey, .base = text("levels/%s/%s", pack->id, row->id),
                         .actors = actors_read(pack->source), .starts = json_list(), .lifts = json_list()};
    Pools pools = {0};
    Json *sources = json_list(), *own = json_list(), *surfaces = json_list();
    Things all = {0};
    for (size_t i = 0; i < row->archive_count; i++) {
        archives[i] = turok3_archive(pack->source, row->archives[i]);
        NEED(archives[i].match == archives[0].match, "the arena %s joins a level of a match and one of the story", row->id);
        for (size_t k = 0; k < archives[i].pools.count; k++) {
            PUSH(&pools, archives[i].pools.items[k]);
        }
        join(&all, &archives[i].scenery);
        join(&arena.instances, &archives[i].instances);
        join(&arena.pickups, &archives[i].pickups);
        json_push(sources, archives[i].source);
    }
    arena.metres = archive_metres(&archives[0]);
    json_push(sources, arena.actors.source);
    Things sealed = seam_rows(archives, row);
    for (size_t i = 0; i < all.count; i++) {
        if (!holds(&sealed, &all.items[i])) {
            PUSH(&arena.scenery, all.items[i]);
        }
    }
    keep_inside(&arena.instances, row->cut, arena.metres);
    keep_inside(&arena.pickups, row->cut, arena.metres);
    add_scenery(&arena);
    add_instances(&arena);
    add_lifts(&arena);
    if (row->cut) {
        cut_close(&arena.walls, row->cut);
    }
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
    if (archives[0].match) {
        ease_ramps(&arena.walls);
    }
    liquid_mark(&arena.walls, &pools, &arena.liquids, arena.metres, surfaces);
    const char *path = text("%s/level.json", arena.base), *geometry = text("%s/level.glb", arena.base);
    const char *collision = text("%s/collision.bin", arena.base);
    Json *document = JSON_NEW({"schema", json_text("motech.level/1")}, {"name", json_text(row->id)}, {"geometry", json_text(geometry)},
                              {"collision", json_text(collision)}, {"surfaces", surfaces}, {"starts", arena.starts},
                              {"instances", thing_rows(&arena.instances, false, arena.metres)},
                              {"pickups", thing_rows(&arena.pickups, true, arena.metres)},
                              {"lifts", arena.lifts}, {"ladders", climb_rows(&arena.walls)},
                              {"nav", nav_graph(archives, arena.metres, row->cut)});
    pack_add(pack, geometry, level_glb(&arena.placed, &pictures), sources);
    pack_add(pack, collision, collision_write_triangles(&arena.walls), sources);
    pack_add(pack, path, json_write(document, false), own);
    PUSH(arenas, (Arena){.id = row->id, .title = row->title, .level = path});
}

void turok3_add_arenas(Pack *pack, Arenas *arenas)
{
    Ints grey = grey_pictures(pack->source);
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        add_arena(pack, &TUROK3_ARENAS[i], &grey, arenas);
    }
}
