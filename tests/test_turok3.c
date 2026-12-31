/* Turok 3: its arenas with their liquids, and its fighters. */
#include <math.h>

#include "core/assets.h"
#include "core/normalization.h"
#include "core/seeds.h"
#include "games/turok3/turok3.h"
#include "test.h"

/* A level sheet that looks up. */
static void add_sheet(Triangles *out, double x0, double x1, double z0, double z1, double y)
{
    Vec a = {{x0, y, z0}}, b = {{x0, y, z1}}, c = {{x1, y, z1}}, d = {{x1, y, z0}};
    PUSH(out, (Triangle){{a, b, c}, SURFACE_GROUND});
    PUSH(out, (Triangle){{a, c, d}, SURFACE_GROUND});
}

/* Two pools over a rectangle of the ground plan. The source turns z over. */
static void add_pool(Pools *out, double x0, double x1, double z0, double z1, double top, double damage)
{
    PUSH(out, (Pool){.x = {x0, x0, x1}, .z = {-z0, -z1, -z1}, .top = top, .damage = damage});
    PUSH(out, (Pool){.x = {x0, x1, x1}, .z = {-z0, -z1, -z0}, .top = top, .damage = damage});
}

static Json *dry_surface(void)
{
    Json *out = json_list();
    json_push(out, JSON_NEW({"solid", json_bool(true)}));
    return out;
}

static double water_of(const Json *surfaces, const Triangle *t)
{
    const Json *height = json_find(surfaces->items[t->surface], "water_y");
    return height ? json_number(height) : -1;
}

static double area_at(const Triangles *solid, const Json *surfaces, double water)
{
    double out = 0;
    for (size_t i = 0; i < solid->count; i++) {
        out += water_of(surfaces, &solid->items[i]) == water ? vec_length(triangle_normal(solid->items[i].corner)) / 2 : 0;
    }
    return out;
}

static void every_arena_is_a_level_of_the_matches_with_a_name_of_its_own(void)
{
    CHECK(ARENA_ROWS == 25);
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        const ArenaRow *row = &TUROK3_ARENAS[i];
        CHECK(row->id && row->title && strlen(row->title) <= 32 && row->archive >= 100 && row->archive <= 124);
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(row->id, TUROK3_ARENAS[k].id) && strcmp(row->title, TUROK3_ARENAS[k].title));
            CHECK(row->archive != TUROK3_ARENAS[k].archive);
        }
    }
}

static void every_arena_has_its_navmesh_its_light_and_its_tour(void)
{
    static const char *const forms[][2] = {{"nav", "/navmesh.bin"}, {"nav", "/seeds.json"}, {"lights", ".json"}, {"light", ".json"},
                                           {"camera", ".json"}, {"audio", ".json"}};
    for (size_t i = 0; i < ARENA_ROWS * COUNT(forms); i++) {
        const ArenaRow *row = &TUROK3_ARENAS[i / COUNT(forms)];
        const char *const *form = forms[i % COUNT(forms)];
        const char *path = text("overlays/turok3/%s/%s%s", form[0], row->id, form[1]);
        bool found = false;
        for (size_t k = 0; k < assets()->count; k++) {
            found = found || !strcmp(assets()->items[k].name, path);
        }
        CHECK(found);
    }
}

static void only_floors_that_lie_in_a_pool_are_wet(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 4, 0);  /* the bed */
    add_sheet(&solid, 0, 4, 0, 4, 5);  /* a bridge over it */
    add_sheet(&solid, 4, 6, 0, 4, 0);  /* a sill that reaches out of the pool */
    add_pool(&pools, 0, 4, 0, 4, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(solid.count == 6 && surfaces->count == 2);
    CHECK(area_at(&solid, surfaces, 3) == 16 && area_at(&solid, surfaces, -1) == 24);
    CHECK(water_of(surfaces, &solid.items[0]) == 3 && !json_find(surfaces->items[1], "damage"));
}

static void a_floor_is_dry_where_the_pools_end_within_it(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 10, 0, 10, 0); /* every corner lies in a pool, and a bay from x 4 to 6 reaches in from one side */
    add_pool(&pools, 0, 4, 0, 10, 3, 0);
    add_pool(&pools, 6, 10, 0, 10, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(surfaces->count == 2);
    CHECK(fabs(area_at(&solid, surfaces, 3) - 80) < 1e-9 && fabs(area_at(&solid, surfaces, -1) - 20) < 1e-9);
}

static void a_liquid_stands_as_high_as_its_drawn_face(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    Doubles faces = {0};
    PUSH(&faces, 9);
    PUSH(&faces, 2.9);
    add_sheet(&solid, 0, 4, 0, 4, 0);
    add_pool(&pools, 0, 4, 0, 4, 3, 5);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &faces, 1, surfaces);
    CHECK(area_at(&solid, surfaces, 2.9) == 16 && surfaces->count == 2);
    CHECK(json_get_number(surfaces->items[1], "damage") == 5);
}

/* A tunnel leads from a pool to a well that stands higher. Its bed is one sheet, and each part of it gets the height over it. */
static void a_bed_under_two_heights_is_cut(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 10, 0);
    add_pool(&pools, 0, 4, 0, 6, 3, 0);
    add_pool(&pools, 0, 4, 6, 10, 5, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(surfaces->count == 3);
    CHECK(fabs(area_at(&solid, surfaces, 3) - 24) < 1e-9 && fabs(area_at(&solid, surfaces, 5) - 16) < 1e-9);
}

/* The pool of a tunnel is higher than its roof, and the liquid ends under the roof. */
static void a_liquid_ends_under_a_roof(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 4, 0);
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 4}}, {{0, 2, 4}}}, SURFACE_GROUND});
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 0}}, {{4, 2, 4}}}, SURFACE_GROUND});
    add_pool(&pools, 0, 4, 0, 4, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(area_at(&solid, surfaces, 1.3) == 16 && surfaces->count == 2);
}

/* A bridge hangs into one end of a pool, and only the bed under it gets the lower height. */
static void a_bridge_lowers_only_what_lies_under_it(void)
{
    Triangles solid = {0};
    Pools pools = {0};
    add_sheet(&solid, 0, 4, 0, 10, 0);
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 3}}, {{0, 2, 3}}}, SURFACE_GROUND});
    PUSH(&solid, (Triangle){{{{0, 2, 0}}, {{4, 2, 0}}, {{4, 2, 3}}}, SURFACE_GROUND});
    add_pool(&pools, 0, 4, 0, 10, 3, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &pools, &(Doubles){0}, 1, surfaces);
    CHECK(fabs(area_at(&solid, surfaces, 1.3) - 12) < 1e-9 && fabs(area_at(&solid, surfaces, 3) - 28) < 1e-9);
}

/* Only a ramp of 45 degrees sinks, with each face that shares its top, so no gap opens. */
static void a_ramp_on_the_edge_becomes_a_floor(void)
{
    Triangles solid = {0};
    Vec low = {{0, 0, 0}}, side = {{4, 0, 0}}, top = {{0, 6, -6}}, back = {{4, 6, -6}}, far = {{0, 6, -9}};
    PUSH(&solid, (Triangle){{low, side, top}, SURFACE_GROUND});
    PUSH(&solid, (Triangle){{top, back, far}, SURFACE_GROUND});
    CHECK(!is_floor(solid.items[0].corner, 45));
    ease_ramps(&solid);
    CHECK(is_floor(solid.items[0].corner, 45) && solid.items[0].corner[0].v[1] == 0);
    CHECK(solid.items[0].corner[2].v[1] == 5.99 && solid.items[1].corner[0].v[1] == 5.99);
    Triangles gentle = {0};
    PUSH(&gentle, (Triangle){{low, side, {{0, 3, -6}}}, SURFACE_GROUND});
    ease_ramps(&gentle);
    CHECK(gentle.items[0].corner[2].v[1] == 3);
}

static void an_arena_without_a_pool_stays_as_it_is(void)
{
    Triangles solid = {0};
    add_sheet(&solid, 0, 4, 0, 4, 0);
    Json *surfaces = dry_surface();
    liquid_mark(&solid, &(Pools){0}, &(Doubles){0}, 1, surfaces);
    CHECK(solid.count == 2 && surfaces->count == 1 && solid.items[0].surface == SURFACE_GROUND);
}

/* A level of 15 parts whose part 14 is the given set, the other parts empty. */
static BytesList level_of(Bytes colours)
{
    BytesList out = {.items = mem(15, sizeof *out.items), .count = 15};
    out.items[14] = colours;
    return out;
}

static void the_colours_of_a_level_are_counted_by_placed_object(void)
{
    static const uint8_t empty[8] = {0, 0, 0, 0, 0, 0, 0, 8}, record[8] = {0, 0, 0, 0, 1, 2, 3}, strange[8] = {0, 0, 0, 3};
    Bytes none = {empty, sizeof empty}, one = SET((Bytes){record, sizeof record});
    BytesList coloured = level_of(SET(none, one, none)), plain_one = level_of(SET(none, none));
    CHECK(turok3_coloured(&coloured, 3) == 1 && turok3_coloured(&plain_one, 2) == 0);
    REFUSED("3 colour members for 2 placed objects", (void)turok3_coloured(&coloured, 2));
    BytesList bad = level_of(SET(SET((Bytes){strange, sizeof strange})));
    REFUSED("unknown kind 3", (void)turok3_coloured(&bad, 1));
}

/* The fighters of this pack, and no other one. test_scope.c holds the lists of the other packs. */
static void the_pack_holds_exactly_the_allowed_fighters(void)
{
    static const char *const allowed[] = {"danielle", "joseph",  "joshua",   "adon",   "spawn",     "spawn_grunt",
                                          "guard",    "warrior", "ancient",  "scientist", "legionnaire", "magmite",
                                          "lost_one", "infestoid", "slave", "swat",   "raptor"};
    CHECK(COUNT(allowed) == FIGHTER_COUNT);
    for (size_t i = 0; i < COUNT(allowed) && i < FIGHTER_COUNT; i++) {
        CHECK(!strcmp(TUROK3_FIGHTERS[i].id, allowed[i]));
    }
}

/* A scene of a trunk with a head, a lock of hair and two arms, whose hands have three fingers of two links. The first joint is the root. */
enum { ROOT, PELVIS, CHEST, HEAD, LOCK, TAIL, ARMS, ARM_JOINTS = 9, MADE_JOINTS = ARMS + 2 * ARM_JOINTS };
static const char *const MADE_NAMES[] = {"pelvis", "chest", "head", "forearm_r", "hand_r", "forearm_l", "hand_l"};
enum { MADE_COUNT = COUNT(MADE_NAMES) };
#define NO_JOINT {-1, "pelvis"}
static const SceneRig MADE_RIG = {
    {{PELVIS, "pelvis"}, {CHEST, "chest"}, {HEAD, "head"}, {ARMS, "forearm_r"}, {ARMS + ARM_JOINTS, "forearm_l"},
     {ARMS + ARM_JOINTS + 1, "hand_l"}, NO_JOINT, NO_JOINT, NO_JOINT, NO_JOINT, NO_JOINT, NO_JOINT, NO_JOINT, NO_JOINT, NO_JOINT, NO_JOINT},
    {{ARMS + 3, ARMS + 5, ARMS + 7}, {ARMS + ARM_JOINTS + 3, ARMS + ARM_JOINTS + 5, ARMS + ARM_JOINTS + 7}},
};

typedef struct {
    int parents[MADE_JOINTS];
    Place rest[MADE_JOINTS], stands[MADE_COUNT];
    Corner corners[MADE_JOINTS];
    Batch batch;
    Batches scene;
} MadeScene;

/* One vertex 10 units ahead of each joint. Every joint but the root rests turned, which the retarget has to ignore. */
static void make_scene(MadeScene *out)
{
    static const Vec ways[] = {{{500, 70, 9}}, {{30, -40, 1000}}, {{0, 0, 400}}, {{0, 0, 300}}, {{0, 80, -100}}, {{0, 20, -100}}};
    static const Vec links[ARM_JOINTS] = {{{200, 0, 100}}, {{0, 0, -300}}, {{0, 0, -20}}, {{0, 0, -20}}, {{0, 0, -50}},
                                          {{0, 10, -20}},  {{0, 0, -50}},  {{0, -30, 0}}, {{0, 0, -50}}};
    static const int above[ARM_JOINTS] = {-1, 0, 1, 1, 3, 1, 5, 1, 7};
    for (int i = 0; i < MADE_JOINTS; i++) {
        const int arm = (i - ARMS) / ARM_JOINTS, link = (i - ARMS) % ARM_JOINTS;
        out->parents[i] = i < ARMS ? i - 1 : above[link] < 0 ? CHEST : ARMS + arm * ARM_JOINTS + above[link];
        out->rest[i] = (Place){i < ARMS ? ways[i] : links[link], {{0.5, 0.5, 0.5, 0.5}}};
        out->rest[i].at.v[0] *= i >= ARMS && !arm ? -1 : 1;
        out->corners[i] = (Corner){.joint = i, .position = {{0, -10, 0}}, .normal = {{0, -127, 0}}, .vertex = (size_t)i};
    }
    out->corners[ROOT].joint = PELVIS;
    out->corners[ROOT].position = (Vec){{0, 0, -1000}}; /* a sole */
    out->batch = (Batch){.skin = {.texture = 7}, .corners = out->corners, .corner_count = MADE_JOINTS};
    out->scene = (Batches){&out->batch, 1, 1};
    static const Vec stands[MADE_COUNT] = {{{0, 6.6, 69.8}}, {{0, 6, 85}}, {{2, 6.6, 116}}, {{-16, 12, 78}}, {{-11, 0, 28}}, {{16, 12, 78}}, {{16, 6, 54}}};
    for (size_t i = 0; i < MADE_COUNT; i++) {
        out->stands[i] = (Place){stands[i], NO_TURN};
    }
}

static Batches fitted_scene(const SceneRig *rig, const MadeScene *made)
{
    return scene_onto(rig, &made->scene, made->parents, made->rest, MADE_JOINTS, MADE_NAMES, made->stands, MADE_COUNT);
}

/* Where a corner stands as the fighter stands straight. */
static Vec stood(const MadeScene *made, const Batches *worn, int corner)
{
    const Corner *at = &worn->items[0].corners[corner];
    return vec_add(made->stands[at->joint].at, at->position);
}

static void a_scene_folds_onto_the_joints_of_a_fighter(void)
{
    MadeScene made;
    make_scene(&made);
    const Batches worn = fitted_scene(&MADE_RIG, &made);
    const Corner *corners = worn.items[0].corners;
    CHECK(worn.count == 1 && worn.items[0].skin.texture == 7 && worn.items[0].corner_count == MADE_JOINTS);
    CHECK(corners[PELVIS].joint == 0 && corners[CHEST].joint == 1 && corners[HEAD].joint == 2 && corners[LOCK].joint == 2);
    CHECK(corners[TAIL].joint == 2 && corners[TAIL].loose && !corners[LOCK].loose && !corners[HEAD].loose && !corners[CHEST].loose);
    for (int i = 0; i < ARM_JOINTS; i++) {
        CHECK(corners[ARMS + i].joint == 3); /* the right hand joint carries the weapon alone */
        CHECK(corners[ARMS + ARM_JOINTS + i].joint == (i ? 6 : 5));
    }
    CHECK(made.corners[LOCK].joint == LOCK && made.corners[HEAD].position.v[1] == -10); /* the scene itself stays as it is */
}

/* The scene is 1700 units tall from its sole to its head joint, and a fighter 130.47. */
static void a_scene_stands_as_tall_and_straight_as_a_fighter(void)
{
    MadeScene made;
    make_scene(&made);
    const Batches worn = fitted_scene(&MADE_RIG, &made);
    const double scale = 130.47 / 1700;
    const Vec sole = stood(&made, &worn, ROOT), head = stood(&made, &worn, HEAD), chest = stood(&made, &worn, CHEST);
    CHECK(fabs(sole.v[2] + 9.42) < 1e-9 && fabs(head.v[2] - 121.05) < 1e-9 && fabs(sole.v[1] - 6.6) < 1e-9);
    CHECK(fabs(chest.v[0]) < 1e-9 && fabs(chest.v[1] - (6.6 - 10 * scale)) < 1e-9 && fabs(chest.v[2] - (-9.42 + 1400 * scale)) < 1e-9);
    CHECK(fabs(head.v[0] - 2) < 1e-9 && head.v[1] < chest.v[1]); /* over the neck of the fighter */
    CHECK(fabs(stood(&made, &worn, LOCK).v[2] - (121.05 - 100 * scale)) < 1e-9);
}

/* The links of the fingers turn to the body, on the left as on the right. */
static void the_hands_of_a_scene_close(void)
{
    MadeScene made;
    make_scene(&made);
    const Batches worn = fitted_scene(&MADE_RIG, &made);
    const int right = ARMS, left = ARMS + ARM_JOINTS;
    for (int link = 0; link < ARM_JOINTS; link++) {
        const Vec a = stood(&made, &worn, right + link), b = stood(&made, &worn, left + link);
        CHECK(fabs(a.v[0] + b.v[0]) < 1e-9 && fabs(a.v[1] - b.v[1]) < 1e-9 && fabs(a.v[2] - b.v[2]) < 1e-9);
    }
    CHECK(stood(&made, &worn, left + 4).v[0] < stood(&made, &worn, left + 3).v[0] - 2);
    CHECK(stood(&made, &worn, left + 8).v[0] < stood(&made, &worn, left + 7).v[0]);
}

static void a_scene_with_other_joints_is_refused(void)
{
    MadeScene made;
    make_scene(&made);
    SceneRig short_hand = MADE_RIG, headless = MADE_RIG;
    short_hand.fingers[1][2] = MADE_JOINTS;
    headless.core[2] = (SceneJoint){MADE_JOINTS, "head"};
    REFUSED("has no finger", (void)fitted_scene(&short_hand, &made));
    REFUSED("has no head", (void)fitted_scene(&headless, &made));
    made.corners[CHEST].joint = MADE_JOINTS;
    REFUSED("a vertex of a scene follows the joint", (void)fitted_scene(&MADE_RIG, &made));
}

/* Each hero has one look named story and may have more with names of their own. A look names every joint of a match but the right hand once. */
static void the_heroes_wear_their_bodies_of_the_story(void)
{
    static const char *const heroes[] = {"danielle", "joseph", "joshua", "adon"}, *const joints[SCENE_CORE] = {
        "pelvis", "thigh_r", "shin_r", "foot_r", "thigh_l", "shin_l", "foot_l", "chest", "clavicle_r", "upper_arm_r", "forearm_r",
        "clavicle_l", "upper_arm_l", "forearm_l", "hand_l", "head"};
    size_t firsts[COUNT(heroes)] = {0};
    for (size_t i = 0; i < SCENE_LOOKS; i++) {
        const SceneLook *look = &TUROK3_SCENES[i];
        const int hero = text_index(heroes, COUNT(heroes), look->fighter);
        CHECK(hero >= 0 && look->id && look->title && strcmp(look->id, "classic") != 0);
        firsts[hero < 0 ? 0 : hero] += !strcmp(look->id, "story");
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(TUROK3_SCENES[k].fighter, look->fighter) != 0 || strcmp(TUROK3_SCENES[k].id, look->id) != 0);
        }
        for (size_t k = 0; k < SCENE_CORE; k++) {
            size_t named = 0;
            for (size_t n = 0; n < SCENE_CORE; n++) {
                named += !strcmp(look->rig->core[n].name, joints[k]);
            }
            CHECK(named == 1 && look->rig->core[k].joint > 0 && (size_t)look->rig->core[k].joint < look->joints);
        }
    }
    for (size_t i = 0; i < COUNT(heroes); i++) {
        CHECK(firsts[i] == 1);
    }
}

/* Ten fighters wear an enemy, none of them a hero, and each names joints that its object has. */
static void the_enemies_wear_their_bodies_of_the_story(void)
{
    for (size_t i = 0; i < ENEMY_LOOKS; i++) {
        const EnemyLook *look = &TUROK3_ENEMIES[i];
        size_t rows = 0, heroes = 0;
        for (size_t k = 0; k < FIGHTER_COUNT; k++) {
            rows += !strcmp(TUROK3_FIGHTERS[k].id, look->fighter);
        }
        for (size_t k = 0; k < SCENE_LOOKS; k++) {
            heroes += !strcmp(TUROK3_SCENES[k].fighter, look->fighter);
        }
        CHECK(rows == 1 && !heroes);
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(TUROK3_ENEMIES[k].fighter, look->fighter) && TUROK3_ENEMIES[k].object != look->object);
        }
        check_swing_rig(&look->rig, look->joints);
    }
}

static void a_level_has_the_unit_of_the_normalization(void)
{
    CHECK(fabs(normalization_level_unit(normalization(), "turok3") - TUROK3_METRES) < 1e-9);
}

/* A record of an actor with a type, and floats or words at places of it. */
static Bytes made_record(size_t size, uint32_t type, const struct {
    size_t at;
    double value;
} *floats, size_t count)
{
    Buffer out = {0};
    put_be32(&out, type);
    put_zeros(&out, size - 4);
    for (size_t i = 0; i < count; i++) {
        float value = (float)floats[i].value;
        uint32_t word;
        memcpy(&word, &value, sizeof word);
        for (size_t k = 0; k < 4; k++) {
            out.data[floats[i].at + k] = (uint8_t)(word >> (24 - 8 * k));
        }
    }
    return bytes_of(&out);
}

/* The hero of the story, then a lift that rises 814 units in 150 ticks with a wait of 7.5, and a platform that only spins. */
static BytesList made_actors(void)
{
    static const struct {
        size_t at;
        double value;
    } hero[] = {{0xF8, 114.688}}, lift[] = {{0x44, -814}, {0x50, 150}, {0x64, 7.5}}, spinner[] = {{0x50, 15}};
    BytesList out = {0};
    Bytes *items = mem(3, sizeof *items);
    items[0] = made_record(416, ACTOR_PLAYER, (const void *)hero, COUNT(hero));
    items[1] = made_record(120, ACTOR_PLATFORM, (const void *)lift, COUNT(lift));
    items[2] = made_record(120, ACTOR_PLATFORM, (const void *)spinner, COUNT(spinner));
    out.items = items;
    out.count = 3;
    return out;
}

static void a_story_level_holds_its_hero_as_a_match_holds_a_fighter(void)
{
    BytesList actors = made_actors();
    const Json *file = normalization();
    double tall = normalization_fact(file, "turok3", "body", "player_height");
    double story = turok3_level_metres(&actors, 14);
    CHECK(fabs(story * (float)114.688 - TUROK3_METRES * tall) < 1e-9 && story > 0.0321 && story < 0.0322);
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        CHECK(turok3_level_metres(&actors, TUROK3_ARENAS[i].archive) == TUROK3_METRES);
    }
}

static void a_platform_that_travels_states_its_way(void)
{
    Actors actors = {.records = made_actors()};
    Things instances = {0};
    PUSH(&instances, (Thing){.object = 9, .actor = 2});
    PUSH(&instances, (Thing){.object = 8, .actor = 1});
    const Json *out = turok3_mechanisms(&actors, &instances, 0.03);
    const Json *platforms = json_get(out, "platforms");
    CHECK(platforms->count == 1 && json_get_int(platforms->items[0], "instance") == 1);
    const Json *path = json_get(platforms->items[0], "path");
    CHECK(fabs(json_get_number(path, "rise_m") + 24.42) < 1e-9 && json_get_number(path, "run_m") == 0);
    CHECK(json_get_number(path, "move_s") == 10 && json_get_number(path, "go_delay_s") == 0.5);
    CHECK(json_get_number(path, "return_delay_s") == 0);
    instances.count = 1;
    CHECK(!turok3_mechanisms(&actors, &instances, 0.03));
}

TestList turok3_tests(void)
{
    static const Test tests[] = {
        {"a_level_has_the_unit_of_the_normalization", a_level_has_the_unit_of_the_normalization},
        {"a_story_level_holds_its_hero_as_a_match_holds_a_fighter", a_story_level_holds_its_hero_as_a_match_holds_a_fighter},
        {"a_platform_that_travels_states_its_way", a_platform_that_travels_states_its_way},
        {"a_scene_folds_onto_the_joints_of_a_fighter", a_scene_folds_onto_the_joints_of_a_fighter},
        {"a_scene_stands_as_tall_and_straight_as_a_fighter", a_scene_stands_as_tall_and_straight_as_a_fighter},
        {"the_hands_of_a_scene_close", the_hands_of_a_scene_close},
        {"a_scene_with_other_joints_is_refused", a_scene_with_other_joints_is_refused},
        {"the_heroes_wear_their_bodies_of_the_story", the_heroes_wear_their_bodies_of_the_story},
        {"the_enemies_wear_their_bodies_of_the_story", the_enemies_wear_their_bodies_of_the_story},
        {"the_pack_holds_exactly_the_allowed_fighters", the_pack_holds_exactly_the_allowed_fighters},
        {"the_colours_of_a_level_are_counted_by_placed_object", the_colours_of_a_level_are_counted_by_placed_object},
        {"every_arena_is_a_level_of_the_matches_with_a_name_of_its_own", every_arena_is_a_level_of_the_matches_with_a_name_of_its_own},
        {"every_arena_has_its_navmesh_its_light_and_its_tour", every_arena_has_its_navmesh_its_light_and_its_tour},
        {"only_floors_that_lie_in_a_pool_are_wet", only_floors_that_lie_in_a_pool_are_wet},
        {"a_floor_is_dry_where_the_pools_end_within_it", a_floor_is_dry_where_the_pools_end_within_it},
        {"a_liquid_stands_as_high_as_its_drawn_face", a_liquid_stands_as_high_as_its_drawn_face},
        {"a_bed_under_two_heights_is_cut", a_bed_under_two_heights_is_cut},
        {"a_liquid_ends_under_a_roof", a_liquid_ends_under_a_roof},
        {"a_bridge_lowers_only_what_lies_under_it", a_bridge_lowers_only_what_lies_under_it},
        {"a_ramp_on_the_edge_becomes_a_floor", a_ramp_on_the_edge_becomes_a_floor},
        {"an_arena_without_a_pool_stays_as_it_is", an_arena_without_a_pool_stays_as_it_is},
    };
    return (TestList){tests, COUNT(tests)};
}
