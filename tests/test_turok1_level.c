/* The arenas of the first game, made in code: their rows, a cut, the machines and the floors that hurt or kill. Places are source units
 * until a file is written. */
#include <math.h>

#include "core/collision.h"
#include "core/files.h"
#include "core/seeds.h"
#include "games/turok1/turok1.h"
#include "test.h"

enum { DRY, HARM, LAVA, PIT, DEADLY, REGIONS };
enum { DOOR = 300, MOVER = 310, FINE_MOVER = 311, PORTAL = 317 };
static const double NEAR = 1e-9;

static void put_word(uint8_t *at, uint32_t word)
{
    for (int i = 0; i < 4; i++) {
        at[i] = (uint8_t)(word >> (24 - 8 * i));
    }
}

static void put_number(uint8_t *at, float value)
{
    uint32_t word;
    memcpy(&word, &value, sizeof word);
    put_word(at, word);
}

/* A level with a region for each kind of ground. A floor that hurts takes 3 of health in each half second. */
static Level made_level(void)
{
    static const uint32_t flags[REGIONS] = {0, 0x80000, 0x400000, 0x4000, 0x80000};
    Bytes *infos = mem(REGIONS, sizeof *infos);
    for (int i = 0; i < REGIONS; i++) {
        uint8_t *row = mem(72, 1);
        put_number(row + 48, 0.5F);
        put_word(row + 52, flags[i]);
        row[65] = i == HARM ? 3 : 100;
        infos[i] = (Bytes){row, 72};
    }
    return (Level){.infos = {infos, REGIONS}, .points = mem(256, sizeof(Vec)), .triangles = mem(256, sizeof(Walked))};
}

static int add_point(Level *level, Vec at)
{
    for (size_t i = 0; i < level->point_count; i++) {
        if (!memcmp(&level->points[i], &at, sizeof at)) {
            return (int)i;
        }
    }
    level->points[level->point_count++] = at;
    return (int)level->point_count - 1;
}

static void add_floor(Level *level, double x0, double x1, double z0, double z1, double y, int region)
{
    int a = add_point(level, (Vec){{x0, y, z0}}), b = add_point(level, (Vec){{x0, y, z1}}), c = add_point(level, (Vec){{x1, y, z1}}),
        d = add_point(level, (Vec){{x1, y, z0}});
    level->triangles[level->triangle_count++] = (Walked){.info = region, .corner = {a, b, c}};
    level->triangles[level->triangle_count++] = (Walked){.info = region, .corner = {a, c, d}};
}

/* A bank of two objects, of which the second has a clip that opens it, and a bank of one stone picture. */
static Source made_banks(void)
{
    static const uint8_t head[] = {1, 2, 1, 1}, picks[] = {0, 0}, colour[] = {0xF8, 0x01};
    Bytes none = bytes_text("none"), stone = SET({head, sizeof head}, SET({picks, sizeof picks}), SET({colour, sizeof colour}));
    Source out = made_source();
    out.data = SET(SET(SET(none, none, SET(none), none), SET(none, none, SET(none, none), none)), SET(stone));
    return out;
}

static Library made_library(Pack *pack)
{
    Bytes data = pack->source->data;
    Spans banks = spans(data, 0);
    Library out = {.pack = pack, .objects = spans(data, banks.items[0].start), .pictures = spans(data, banks.items[1].start)};
    out.read = mem(out.objects.count * POSES, sizeof *out.read);
    return out;
}

/* Makes an object a box in a pose, its foot at a height. */
static void make_box(Library *library, int number, Pose pose, double x, double y, double z, double foot)
{
    static const int sides[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    SceneBatch *batch = mem(1, sizeof *batch);
    batch->vertices = (N64Vertices){mem(8, sizeof *batch->vertices.items), 8};
    batch->points = mem(8, sizeof *batch->points);
    batch->normals = mem(8, sizeof *batch->normals);
    for (int i = 0; i < 8; i++) {
        batch->points[i] = (Vec){{i & 4 ? x / 2 : -x / 2, foot + (i & 2 ? y : 0), i & 1 ? z / 2 : -z / 2}};
        batch->normals[i] = (Vec){{0, 1, 0}};
    }
    for (int i = 0; i < 6; i++) {
        PUSH(&batch->faces, ((Face){{sides[i][0], sides[i][1], sides[i][2]}}));
        PUSH(&batch->faces, ((Face){{sides[i][0], sides[i][2], sides[i][3]}}));
    }
    library->read[number * POSES + (int)pose] = (SceneObject){.number = number, .pose = pose, .items = batch, .count = 1, .read = true};
}

/* A row of one actor with its travel, its seconds and its wait. */
static BytesList made_actors(int travel, int seconds, int wait)
{
    uint8_t *row = mem(80, 1);
    row[78] = (uint8_t)travel;
    row[74] = (uint8_t)seconds;
    row[67] = (uint8_t)wait;
    Bytes *out = mem(1, sizeof *out);
    out[0] = (Bytes){row, 80};
    return (BytesList){out, 1};
}

/* What one machine at a place does to a level. */
typedef struct {
    Placements drawn;
    Triangles solid;
    Json *lifts;
} Stood;

static Stood stand(Library *library, Level *level, int object, int type, Vec at)
{
    PUSH(&level->instances, ((Thing){.object = object, .type = type, .at = at, .scale = {{1, 1, 1}}}));
    Stood out = {.lifts = json_list()};
    Machines machines = {.pack = library->pack, .library = library, .base = "levels/turok1/made", .drawn = &out.drawn, .solid = &out.solid,
                         .lifts = out.lifts};
    level_machines(&machines, level, &(Box){0});
    return out;
}

static void the_arenas_of_turok_1_stand_in_the_file_of_their_level(void)
{
    CHECK(TUROK1_ARENA_COUNT >= 6 && TUROK1_SCORE.level_count == TUROK1_ARENA_COUNT);
    for (size_t i = 0; i < TUROK1_ARENA_COUNT; i++) {
        const TurokArena *arena = &TUROK1_ARENAS[i];
        CHECK(!strcmp(TUROK1_SCORE.levels[i].arena, arena->id) && TUROK1_SCORE.levels[i].first == arena->archive);
        CHECK(!strncmp(arena->id, "l0", 2) && arena->id[2] >= '1' && arena->id[2] <= '8');
        CHECK(!i || arena->id[2] >= TUROK1_ARENAS[i - 1].id[2]);
        bool parted = false;
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(arena->id, TUROK1_ARENAS[k].id) != 0);
            parted = parted || (TUROK1_ARENAS[k].archive == arena->archive && TUROK1_ARENAS[i - 1].archive != arena->archive);
        }
        CHECK(!parted); /* the reader keeps one archive at a time */
    }
}

static void each_song_of_the_story_of_turok_1_has_a_gain(void)
{
    static const int songs[] = {0, 1, 3, 4, 5, 7, 8, 9, 13, 14};
    for (size_t i = 0; i < COUNT(songs); i++) {
        bool found = false;
        for (size_t k = 0; k < TUROK1_SCORE.gain_count; k++) {
            found = found || (TUROK1_SCORE.gains[k].song == songs[i] && TUROK1_SCORE.gains[k].gain > 0 && TUROK1_SCORE.gains[k].gain < 1);
        }
        CHECK(found);
    }
}

static void a_cut_ends_the_ground_at_its_sides(void)
{
    Level level = made_level();
    add_floor(&level, 0, 1000, 0, 1000, 0, DRY);
    add_floor(&level, 1000, 2000, 0, 1000, 0, DRY);
    add_floor(&level, 0, 1000, 3000, 4000, 0, DRY); /* outside of the box */
    Box box = {250, -500, 1500, 750};
    Level cut = level_cut(&level, &box);
    double area = 0;
    for (size_t i = 0; i < cut.triangle_count; i++) {
        Vec corner[3];
        for (int k = 0; k < 3; k++) {
            corner[k] = cut.points[cut.triangles[i].corner[k]];
            CHECK(box_holds(&box, corner[k]));
        }
        CHECK(triangle_normal(corner).v[1] > 0);
        area += vec_length(triangle_normal(corner)) / 2;
    }
    CHECK(fabs(area - 1250.0 * 750) < 1e-3);
    CHECK(level.triangle_count == 6 && level.point_count == 10);
    /* The parts still hang together over shared points. */
    Ground ground;
    Soup soup = collision_read(level_collision(&cut, &(Triangles){0}, nullptr, &ground));
    const uint8_t *joined = soup_island(&soup, nullptr, (Vec){{300 * TUROK1_METRES, 0, 300 * TUROK1_METRES}});
    for (size_t i = 0; i < soup.face_count; i++) {
        CHECK(joined[i]);
    }
    CHECK(level_cut(&level, &(Box){0}).triangle_count == level.triangle_count);
    REFUSED("no ground lies in the box", (void)level_cut(&level, &(Box){5000, 5000, 6000, 6000}));
}

static void a_wall_stands_where_the_archive_goes_on(void)
{
    Source source = made_banks();
    Pack pack = pack_new("turok1", &source, "turok1", "1");
    Library library = made_library(&pack);
    make_box(&library, 0, POSE_STILL, 100, 100, 100, 0);
    Level level = made_level();
    add_floor(&level, 0, 1000, 0, 1000, 40, DRY);
    /* The ground goes on beyond the high x and the low z side. */
    Box box = {-100, 100, 800, 1100};
    Level cut = level_cut(&level, &box);
    static const double places[] = {400, 840, 2000};
    for (size_t i = 0; i < COUNT(places); i++) {
        PUSH(&level.placements, ((Placement){.at = {{places[i], 40, 400}}, .scale = {{1, 1, 1}}, .turns = 0}));
    }
    Placements drawn = level_scenery(&library, &level, &box);
    CHECK(drawn.count == 2); /* the second box has its middle outside and reaches in */
    Triangles walls = level_close(&library, &level, &cut, &box, &drawn);
    CHECK(drawn.count == 4 && walls.count > 0 && walls.count % 2 == 0);
    double low = INFINITY, high = -INFINITY;
    size_t looks[2] = {0};
    for (size_t i = 0; i < walls.count; i++) {
        Vec normal = triangle_normal(walls.items[i].corner);
        looks[0] += normal.v[0] < 0 && normal.v[2] == 0;
        looks[1] += normal.v[2] > 0 && normal.v[0] == 0;
        for (int k = 0; k < 3; k++) {
            low = fmin(low, walls.items[i].corner[k].v[1]);
            high = fmax(high, walls.items[i].corner[k].v[1]);
        }
    }
    CHECK(looks[0] && looks[1] && looks[0] + looks[1] == walls.count); /* each looks into the box */
    CHECK(low < 40 * TUROK1_METRES && high > 40 * TUROK1_METRES + 8);  /* no fighter jumps over it */
    Ints objects = {0};
    Bytes blob;
    const Json *file = glb_parts(level_model(&library, &drawn, &objects), &blob);
    CHECK(json_get(file, "meshes")->count == 3 && objects.count == 1);
    CHECK(level_close(&library, &level, &cut, &(Box){0}, &drawn).count == 0);
}

static void a_mover_between_two_floors_is_a_lift(void)
{
    Source source = made_banks();
    Pack pack = pack_new("turok1", &source, "turok1", "1");
    Library library = made_library(&pack);
    make_box(&library, 0, POSE_REST, 100, 10, 100, 0);
    for (int far = 0; far < 2; far++) {
        Level level = made_level();
        level.actors = made_actors(2, 4, 3);
        add_floor(&level, -400, 0, 0, 100, 0, DRY);
        add_floor(&level, 0, 100, 0, 100, 0, DRY); /* the ground on the deck */
        add_floor(&level, 100, 400, 0, 100, far ? 300 : 102.4, DRY);
        Stood stood = stand(&library, &level, 0, MOVER, (Vec){{50, -10, 50}});
        CHECK(stood.drawn.count == 1 && stood.lifts->count == (far ? 0U : 1U));
        CHECK(level.triangle_count == (far ? 6U : 4U)); /* the lift takes its ground along */
        if (far) {
            CHECK(!stood.drawn.items[0].node);
            continue;
        }
        const Json *row = stood.lifts->items[0];
        double rest[2];
        Vec stops[2];
        json_numbers(json_get(row, "rest"), rest, 2);
        for (int k = 0; k < 2; k++) {
            json_numbers(json_get(row, "stops")->items[k], stops[k].v, 3);
        }
        CHECK(!strcmp(json_get_text(row, "node"), "lift0") && !strcmp(stood.drawn.items[0].node, "lift0"));
        CHECK(stops[0].v[1] == 0 && fabs(stops[1].v[1] - 4.096) < NEAR && stops[0].v[0] == 2 && stops[0].v[2] == 2);
        CHECK(fabs(json_get_number(row, "speed") - 1.024) < NEAR && rest[0] == 1 && rest[1] == 3);
        CHECK(pack_find(&pack, "levels/turok1/made/lift0.bin") && stood.solid.count == 0);
    }
}

static void a_bar_under_ground_and_a_mover_of_another_island_are_no_lifts(void)
{
    Source source = made_banks();
    Pack pack = pack_new("turok1", &source, "turok1", "1");
    Library library = made_library(&pack);
    Level level = made_level();
    make_box(&library, 0, POSE_REST, 100, 200, 100, 0);
    level.actors = made_actors(-4, 4, 0);
    add_floor(&level, -400, 400, -50, 50, 0, DRY);
    add_floor(&level, 60, 400, -50, 50, 200, DRY); /* over the tunnel */
    Stood bar = stand(&library, &level, 0, MOVER, (Vec){{0, 0, 0}});
    CHECK(bar.lifts->count == 0 && fabs(bar.drawn.items[0].at.v[1] + 204.8) < NEAR);
    /* One that has the tunnel at one side only is no lift either. */
    level = made_level();
    level.actors = made_actors(-4, 4, 0);
    add_floor(&level, -400, -50, -50, 50, 0, DRY);
    add_floor(&level, 60, 400, -50, 50, 200, DRY);
    CHECK(stand(&library, &level, 0, MOVER, (Vec){{0, 0, 0}}).lifts->count == 0);
    make_box(&library, 0, POSE_REST, 100, 10, 100, 0);
    for (int far = 0; far < 2; far++) {
        Level two = made_level();
        two.actors = made_actors(2, 4, 0);
        add_floor(&two, -400, 0, 0, 100, 0, DRY);
        add_floor(&two, 100, 400, 0, 100, 102.4, DRY);
        /* a slope joins both floors, and another island lies apart */
        int a = add_point(&two, (Vec){{0, 0, 100}}), b = add_point(&two, (Vec){{0, 0, 300}}), c = add_point(&two, (Vec){{100, 102.4, 100}});
        two.triangles[two.triangle_count++] = (Walked){.corner = {a, b, c}};
        add_floor(&two, 5000, 6000, 0, 100, 0, DRY);
        PUSH(&two.instances, ((Thing){.type = MOVER, .at = {{50, -10, 50}}, .scale = {{1, 1, 1}}}));
        Placements drawn = {0};
        Triangles solid = {0};
        Vec home = {{far ? 220 : -4, 0, 2}};
        Machines machines = {.pack = &pack, .library = &library, .base = text("levels/turok1/made%d", far), .drawn = &drawn,
                             .solid = &solid, .home = &home, .lifts = json_list()};
        level_machines(&machines, &two, &(Box){0});
        CHECK(machines.lifts->count == (far ? 0U : 1U) && drawn.count == 1);
    }
}

static void a_fine_mover_goes_a_fifth_of_the_way(void)
{
    Source source = made_banks();
    Pack pack = pack_new("turok1", &source, "turok1", "1");
    Library library = made_library(&pack);
    make_box(&library, 0, POSE_REST, 100, 10, 100, 0);
    Level level = made_level();
    level.actors = made_actors(-10, 4, 0);
    add_floor(&level, -400, 0, 0, 100, 0, DRY);
    add_floor(&level, 100, 400, 0, 100, -102.4, DRY);
    Stood stood = stand(&library, &level, 0, FINE_MOVER, (Vec){{50, -10, 50}});
    CHECK(stood.lifts->count == 1);
    double rest[2];
    json_numbers(json_get(stood.lifts->items[0], "rest"), rest, 2);
    CHECK(rest[0] == 1 && rest[1] == 2); /* it waits for an event that no arena has */
}

static void what_parts_the_ground_stands_open(void)
{
    Source source = made_banks();
    Pack pack = pack_new("turok1", &source, "turok1", "1");
    Library library = made_library(&pack);
    enum { SHUT, OPENS };
    static const struct {
        int object, type, travel;
        double height, foot;
        Pose pose;
        bool solid;
    } cases[] = {
        {OPENS, DOOR, 4, 100, 0, POSE_OPEN, false},    /* a door opens */
        {SHUT, PORTAL, 100, 100, 0, POSE_REST, true},  /* a portal has no clip for it, and nobody walks through one */
        {OPENS, DOOR, 4, 30, 0, POSE_REST, false},     /* a switch in the floor closes no way */
        {SHUT, MOVER, -3, 100, -153.6, POSE_REST, false}, /* a bar that a switch would sink is sunk */
        {SHUT, MOVER, 1, 100, 0, POSE_REST, true},     /* one that stays in the way at both stops is solid */
        {SHUT, MOVER, 9, 100, 0, POSE_REST, true},     /* and so is one that would hang in the air */
    };
    for (size_t i = 0; i < COUNT(cases); i++) {
        make_box(&library, cases[i].object, POSE_REST, 10, cases[i].height, 100, 0);
        make_box(&library, cases[i].object, POSE_OPEN, 10, cases[i].height, 100, 200);
        Level level = made_level();
        level.actors = made_actors(cases[i].travel, 5, 0);
        add_floor(&level, -400, 400, -50, 50, 0, DRY);
        Stood stood = stand(&library, &level, cases[i].object, cases[i].type, (Vec){{0, 0, 0}});
        CHECK(stood.drawn.count == 1 && stood.drawn.items[0].pose == cases[i].pose && (stood.solid.count > 0) == cases[i].solid);
        CHECK(fabs(stood.drawn.items[0].at.v[1] - cases[i].foot) < NEAR && stood.lifts->count == 0 && level.triangle_count == 2);
    }
    /* A door at the end of the ground leads nowhere, so it stays shut. */
    Level level = made_level();
    level.actors = made_actors(4, 0, 0);
    make_box(&library, OPENS, POSE_REST, 10, 100, 100, 0);
    add_floor(&level, -400, 0, -50, 50, 0, DRY);
    Stood stood = stand(&library, &level, OPENS, DOOR, (Vec){{0, 0, 0}});
    CHECK(stood.drawn.items[0].pose == POSE_REST && stood.solid.count == 0);
}

static void a_mover_stands_where_it_carries_ground(void)
{
    Source source = made_banks();
    Pack pack = pack_new("turok1", &source, "turok1", "1");
    Library library = made_library(&pack);
    make_box(&library, 0, POSE_REST, 40, 200, 40, 0);
    for (int up = 0; up < 2; up++) {
        Level level = made_level();
        level.actors = made_actors(3, 5, 0);
        add_floor(&level, -100, 100, -100, 100, up ? 153.6 : 0, DRY);
        Stood stood = stand(&library, &level, 0, MOVER, (Vec){{0, -200, 0}});
        CHECK(fabs(stood.drawn.items[0].at.v[1] - (up ? -46.4 : -200)) < NEAR && stood.solid.count == 0);
    }
}

static void a_floor_that_hurts_lies_under_a_thin_layer_and_lava_alone_does_not(void)
{
    Level level = made_level();
    add_floor(&level, 0, 500, 0, 500, 100, DRY);
    add_floor(&level, 500, 1000, 0, 500, 100, HARM);
    add_floor(&level, 1000, 1500, 0, 500, 100, LAVA);
    Ground ground;
    Soup soup = collision_read(level_collision(&level, &(Triangles){0}, nullptr, &ground));
    CHECK(ground.surfaces->count == 3 && soup.face_count == 6 && ground.pits->count == 0);
    CHECK(soup.surfaces[0] == 0 && soup.surfaces[2] == 1 && soup.surfaces[3] == 1 && soup.surfaces[4] == 0);
    const Json *layer = ground.surfaces->items[1];
    CHECK(json_get_number(layer, "damage") == 6 && fabs(json_get_number(layer, "water_y") - 4.38) < NEAR);
    CHECK(json_get(ground.surfaces->items[2], "climb")->truth);
}

static void a_wet_floor_with_no_water_over_it_is_dry(void)
{
    for (int deep = 0; deep < 2; deep++) {
        Level level = made_level();
        add_floor(&level, 0, 500, 0, 500, deep ? -100 : 0, DRY); /* the water of its region ends at 0 */
        level.triangles[0].flags = level.triangles[1].flags = 1;
        Ground ground;
        Soup soup = collision_read(level_collision(&level, &(Triangles){0}, nullptr, &ground));
        CHECK(ground.surfaces->count == (deep ? 3U : 2U) && soup.surfaces[0] == deep && soup.surfaces[1] == deep);
    }
}

static void ground_that_kills_is_a_piece_with_a_point_on_it(void)
{
    static const int kinds[] = {PIT, DEADLY};
    for (size_t n = 0; n < COUNT(kinds); n++) {
        Level level = made_level();
        add_floor(&level, 0, 500, 0, 500, 0, DRY);
        add_floor(&level, 500, 1000, 0, 500, 0, kinds[n]);
        Ground ground;
        Soup soup = collision_read(level_collision(&level, &(Triangles){0}, nullptr, &ground));
        CHECK(soup.face_count == 4 && ground.surfaces->count == 2 && ground.pits->count == 1);
        Vec point;
        json_numbers(ground.pits->items[0], point.v, 3);
        CHECK(point.v[0] > 20 && point.v[1] == 0);
        const uint8_t *piece = soup_island(&soup, nullptr, point);
        size_t count = 0;
        for (size_t i = 0; i < soup.face_count; i++) {
            count += piece[i];
            for (int k = 0; k < 3; k++) {
                CHECK(!piece[i] || soup.points[soup.faces[i].corner[k]].v[0] >= 20);
            }
        }
        CHECK(count == 2);
    }
    /* A box over the whole ring would take the island in its middle, so it falls into parts. */
    Level ring = made_level();
    add_floor(&ring, 0, 900, 0, 300, 0, PIT);
    add_floor(&ring, 0, 900, 600, 900, 0, PIT);
    add_floor(&ring, 0, 300, 300, 600, 0, PIT);
    add_floor(&ring, 600, 900, 300, 600, 0, PIT);
    add_floor(&ring, 300, 600, 300, 600, 0, DRY);
    Ground ground;
    (void)level_collision(&ring, &(Triangles){0}, nullptr, &ground);
    CHECK(ground.pits->count > 1);
}

static void the_seeds_name_each_ground_that_kills(void)
{
    static const char kill[] = "{\"list\": \"nav\", \"number\": 0}";
    const Json *bounds = json_read(bytes_text("{\"low\": [0, 0, 0], \"high\": [10, 5, 10]}"), "bounds");
    const Json *seeds = json_read(bytes_text(text("{\"kill\": [%s]}", kill)), "seeds");
    /* The last point lies outside of the navmesh, on ground of another part of the archive. */
    const Json *one = json_read(bytes_text("{\"nav\": {\"points\": [[1, -9, 1], [99, 0, 0]]}}"), "one");
    const Json *two = json_read(bytes_text("{\"nav\": {\"points\": [[1, -9, 1], [9, 0, 0]]}}"), "two");
    turok1_check_kill(one, seeds, bounds, "seeds");
    turok1_check_kill(json_read(bytes_text("{}"), "none"), seeds, bounds, "seeds");
    REFUSED("kill does not name the point 1", turok1_check_kill(two, seeds, bounds, "seeds"));
    const char *many = kill;
    for (int i = 0; i < 32; i++) {
        many = text("%s, %s", many, kill);
    }
    seeds = json_read(bytes_text(text("{\"kill\": [%s]}", many)), "seeds");
    REFUSED("holds 32 kill boxes and not 33", turok1_check_kill(one, seeds, bounds, "seeds"));
}

TestList turok1_level_tests(void)
{
    static const Test tests[] = {
        {"the_arenas_of_turok_1_stand_in_the_file_of_their_level", the_arenas_of_turok_1_stand_in_the_file_of_their_level},
        {"each_song_of_the_story_of_turok_1_has_a_gain", each_song_of_the_story_of_turok_1_has_a_gain},
        {"a_cut_ends_the_ground_at_its_sides", a_cut_ends_the_ground_at_its_sides},
        {"a_wall_stands_where_the_archive_goes_on", a_wall_stands_where_the_archive_goes_on},
        {"a_mover_between_two_floors_is_a_lift", a_mover_between_two_floors_is_a_lift},
        {"a_bar_under_ground_and_a_mover_of_another_island_are_no_lifts", a_bar_under_ground_and_a_mover_of_another_island_are_no_lifts},
        {"a_fine_mover_goes_a_fifth_of_the_way", a_fine_mover_goes_a_fifth_of_the_way},
        {"what_parts_the_ground_stands_open", what_parts_the_ground_stands_open},
        {"a_mover_stands_where_it_carries_ground", a_mover_stands_where_it_carries_ground},
        {"a_floor_that_hurts_lies_under_a_thin_layer_and_lava_alone_does_not",
         a_floor_that_hurts_lies_under_a_thin_layer_and_lava_alone_does_not},
        {"a_wet_floor_with_no_water_over_it_is_dry", a_wet_floor_with_no_water_over_it_is_dry},
        {"ground_that_kills_is_a_piece_with_a_point_on_it", ground_that_kills_is_a_piece_with_a_point_on_it},
        {"the_seeds_name_each_ground_that_kills", the_seeds_name_each_ground_that_kills},
    };
    return (TestList){tests, COUNT(tests)};
}
