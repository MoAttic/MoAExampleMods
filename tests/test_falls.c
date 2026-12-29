/* Where a fighter falls and never comes back, on ground made in code. A ledge at height 10 ends at x 0 and its cliff goes down from there.
 * Places are metres. */
#include "bake.h"
#include "test.h"

static const BakeSettings SETTINGS = {.radius = 0.8192, .height = 3.6864, .climb = 0.6144, .slope = 45, .jump = 2, .drop = 4.5};

static void add_floor(Triangles *out, double x0, double x1, double y)
{
    const Vec c[] = {{{x0, y, 0}}, {{x0, y, 8}}, {{x1, y, 8}}, {{x1, y, 0}}};
    PUSH(out, (Triangle){{c[0], c[1], c[2]}, NAV_WALK});
    PUSH(out, (Triangle){{c[0], c[2], c[3]}, NAV_WALK});
}

static void add_wall(Triangles *out, double x, double low, double high)
{
    const Vec c[] = {{{x, low, -1}}, {{x, low, 9}}, {{x, high, 9}}, {{x, high, -1}}};
    PUSH(out, (Triangle){{c[0], c[1], c[2]}, 0});
    PUSH(out, (Triangle){{c[0], c[2], c[3]}, 0});
}

static NavPoly made_poly(double x0, double x1, double y)
{
    return (NavPoly){.verts = {{{x0, y, 1}}, {{x0, y, 7}}, {{x1, y, 7}}, {{x1, y, 1}}}, .neighbours = {-1, -1, -1, -1}, .count = 4,
                     .area = NAV_WALK};
}

/* Checks the arena with a start on each of its polygons, so each has a way back. Answers how many falls end in the kill boxes. */
static size_t covered(const Triangles *areas, NavPoly *polys, size_t count, Json *kill)
{
    Json *starts = json_list();
    for (size_t i = 0; i < count; i++) {
        const double *a = polys[i].verts[0].v, *b = polys[i].verts[2].v;
        double middle[] = {(a[0] + b[0]) / 2, a[1], (a[2] + b[2]) / 2};
        json_push(starts, JSON_NEW({"position", json_floats(middle, 3)}));
    }
    const Json *spawns = JSON_NEW({"starts", starts}, {"items", json_list()}, {"kill", kill});
    const Json *waypoints = JSON_NEW({"points", json_list()});
    NavMesh mesh = {.polys = polys, .poly_count = count};
    return bake_check_falls(&mesh, areas, nullptr, 0, spawns, waypoints, &SETTINGS);
}

static void check(const Triangles *areas, NavPoly *polys, size_t count) { CHECK(covered(areas, polys, count, json_list()) == 0); }

static void a_floor_under_a_cliff_with_no_way_back_is_refused(void)
{
    Triangles areas = {0};
    NavPoly ledge = made_poly(-8, -0.8, 10);
    add_floor(&areas, -9, 0, 10);
    add_wall(&areas, 0, 0, 10);
    add_floor(&areas, 0, 9, 0);
    REFUSED("a fighter can fall to", check(&areas, &ledge, 1));
}

static void a_slot_between_a_cliff_and_a_pier_catches_nobody(void)
{
    for (int wide = 0; wide < 2; wide++) {
        double pier = wide ? 2.5 : 0.7;
        Triangles areas = {0};
        NavPoly polys[] = {made_poly(-8, -0.8, 10), made_poly(pier + 0.8, 8, 4)};
        add_floor(&areas, -9, 0, 10);
        add_wall(&areas, 0, 0, 10);
        add_floor(&areas, 0, 9, 0); /* goes on under the pier */
        add_floor(&areas, pier, 9, 4);
        if (wide) {
            REFUSED("a fighter can fall to", check(&areas, polys, COUNT(polys)));
        } else {
            check(&areas, polys, COUNT(polys));
        }
    }
}

/* The foot of the cliff lies a centimetre past a step of the check, which still finds the floor there. */
static void a_place_in_the_face_of_the_cliff_is_no_landing(void)
{
    Triangles areas = {0};
    NavPoly ledge = made_poly(-8, -0.8, 10);
    add_floor(&areas, -9, 0, 10);
    add_wall(&areas, 0.21, 0, 10);
    add_floor(&areas, 0.21, 9, 0);
    Json *kill = json_list();
    json_push(kill, JSON_NEW({"low", json_floats((double[]){0.21, -1, 0}, 3)}, {"high", json_floats((double[]){9, 1.5, 8}, 3)}));
    CHECK(covered(&areas, &ledge, 1, kill) > 0);
}

static void a_shaft_that_takes_no_body_is_no_fall(void)
{
    Triangles areas = {0};
    NavPoly ledge = made_poly(-8, -0.8, 10);
    add_floor(&areas, -9, 0, 10);
    add_wall(&areas, 0, 0, 10);
    add_wall(&areas, 1.2, 0, 14);
    add_floor(&areas, 0, 1.2, 0);
    check(&areas, &ledge, 1);
}

static void no_bot_drops_into_a_kill_box(void)
{
    NavLink rows[] = {{{{-1, 10, 4}}, {{2, 0, 4}}, NAV_DROP, false},   /* into the pit */
                      {{{-1, 10, 4}}, {{-4, 0, 4}}, NAV_DROP, false},  /* down on the other side */
                      {{{-1, 10, 4}}, {{2, 0.5, 4}}, NAV_JUMP, true}}; /* no drop, so the check of the falls judges it */
    Json *kill = json_list();
    CHECK(bake_safe_links(&(NavLinks){rows, COUNT(rows), COUNT(rows)}, kill, &SETTINGS).count == 3);
    json_push(kill, JSON_NEW({"low", json_floats((double[]){0, -1, 0}, 3)}, {"high", json_floats((double[]){9, 1.5, 8}, 3)}));
    NavLinks safe = bake_safe_links(&(NavLinks){rows, COUNT(rows), COUNT(rows)}, kill, &SETTINGS);
    CHECK(safe.count == 2 && safe.items[0].end.v[0] == -4 && safe.items[1].kind == NAV_JUMP);
}

/* A ledge at height 10 that ends at x 0, over a floor at height 0 that a bot walks from one x to another. */
static size_t drops_to(double x0, double x1)
{
    Triangles areas = {0};
    add_floor(&areas, -9, 0, 10);
    add_floor(&areas, -9, 9, 0);
    NavPoly polys[] = {made_poly(-8, -0.8, 10), made_poly(x0, x1, 0)};
    BakeSettings settings = SETTINGS;
    settings.drop = 40;
    NavLinks links = bake_links(&(NavMesh){.polys = polys, .poly_count = COUNT(polys)}, &areas, &settings);
    for (size_t i = 0; i < links.count; i++) {
        CHECK(links.items[i].kind == NAV_DROP && !links.items[i].both && links.items[i].end.v[0] > 0);
    }
    return links.count;
}

static void no_bot_drops_through_a_floor(void)
{
    CHECK(drops_to(0.8, 8) == 1);
    CHECK(drops_to(-8, -0.8) == 0);
}

TestList falls_tests(void)
{
    static const Test tests[] = {
        {"a_floor_under_a_cliff_with_no_way_back_is_refused", a_floor_under_a_cliff_with_no_way_back_is_refused},
        {"a_slot_between_a_cliff_and_a_pier_catches_nobody", a_slot_between_a_cliff_and_a_pier_catches_nobody},
        {"a_place_in_the_face_of_the_cliff_is_no_landing", a_place_in_the_face_of_the_cliff_is_no_landing},
        {"no_bot_drops_into_a_kill_box", no_bot_drops_into_a_kill_box},
        {"no_bot_drops_through_a_floor", no_bot_drops_through_a_floor},
        {"a_shaft_that_takes_no_body_is_no_fall", a_shaft_that_takes_no_body_is_no_fall},
    };
    return (TestList){tests, COUNT(tests)};
}
