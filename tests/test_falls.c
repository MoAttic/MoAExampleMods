/* Where a fighter falls and never comes back, on ground made in code. A ledge at height 10 ends at x 0 and its cliff goes down from there.
 * Places are metres. */
#include <math.h>

#include "bake.h"
#include "core/seeds.h"
#include "test.h"

static const BakeSettings SETTINGS = {.radius = 0.8192, .reach = 1.1264, .height = 3.6864, .climb = 0.6144, .slope = 45, .jump = 2, .drop = 4.5};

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

/* A lower surface goes on from a higher one. Over one deep bed both are the same water. Behind a high bed the lower one is a basin under a
 * waterfall. */
static void a_lower_surface_of_the_same_water_is_no_fall(void)
{
    for (int basin = 0; basin < 2; basin++) {
        Triangles areas = {0};
        NavPoly pool = made_poly(-8, -1.2, 8);
        pool.area = NAV_SWIM;
        add_floor(&areas, -9, 0, 8);
        add_floor(&areas, 0, 9, 5);
        for (size_t i = 0; i < areas.count; i++) {
            areas.items[i].surface = NAV_SWIM;
        }
        const size_t beds = areas.count;
        add_floor(&areas, -9, 0, basin ? 6 : 0);
        add_floor(&areas, 0, 9, 0);
        for (size_t i = beds; i < areas.count; i++) {
            areas.items[i].surface = 0;
        }
        if (basin) {
            add_wall(&areas, 0, 0, 6);
            REFUSED("a fighter can fall to", check(&areas, &pool, 1));
        } else {
            check(&areas, &pool, 1);
        }
    }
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
    CHECK(drops_to(1.13, 8) == 2); /* one at each end of the 6 metres of the ledge */
    CHECK(drops_to(-8, -0.8) == 0);
}

/* The links between a ledge at height 10 that ends at x 0 and a floor at another height beyond it, with one more wall or floor. */
static NavLinks links_past(double floor, const Triangles *more)
{
    Triangles areas = {0};
    add_floor(&areas, -9, 0, 10);
    add_floor(&areas, 0, 9, floor);
    for (size_t i = 0; i < more->count; i++) {
        PUSH(&areas, more->items[i]);
    }
    NavPoly polys[] = {made_poly(-8, -0.8, 10), made_poly(1.13, 8, floor)};
    BakeSettings settings = SETTINGS;
    settings.drop = 40;
    return bake_links(&(NavMesh){.polys = polys, .poly_count = COUNT(polys)}, &areas, &settings);
}

static void a_link_needs_room_for_the_whole_body(void)
{
    for (int kind = 0; kind < 2; kind++) {
        double floor = kind ? 0 : 8.5;
        Triangles none = {0}, step = {0}, rail = {0}, ceiling = {0}, balcony = {0};
        add_wall(&step, 0, 10, 10.4);
        add_wall(&rail, 0, 10, 11);
        add_floor(&ceiling, -9, 9, 13);
        add_floor(&balcony, 1.2, 9, (floor + 10) / 2 + 1);
        const NavLinks clear = links_past(floor, &none);
        CHECK(clear.count == 2);
        for (size_t i = 0; i < clear.count; i++) {
            CHECK(clear.items[i].end.v[0] > 1.1 * SETTINGS.reach && clear.items[i].end.v[0] < 1.4); /* the lip at x 0 holds nobody */
        }
        CHECK(links_past(floor, &step).count == 2);
        CHECK(links_past(floor, &rail).count == 0);
        CHECK(links_past(floor, &ceiling).count == 0);
        CHECK(links_past(floor, &balcony).count == 0);
    }
}

/* A post stands before the middle of the ledge, and the rest of the ledge is free. */
static void a_long_ledge_has_links_beside_a_post(void)
{
    Triangles post = {0};
    const Vec c[] = {{{0.8, 0, 3.5}}, {{0.8, 0, 4.5}}, {{0.8, 14, 4.5}}, {{0.8, 14, 3.5}}};
    PUSH(&post, (Triangle){{c[0], c[1], c[2]}, 0});
    PUSH(&post, (Triangle){{c[0], c[2], c[3]}, 0});
    NavLinks links = links_past(0, &post);
    CHECK(links.count == 2);
    for (size_t i = 0; i < links.count; i++) {
        CHECK(fabs(links.items[i].start.v[2] - 4) > 1);
    }
}

/* The one link of a lift with one floor at each stop. */
static NavLink lift_link(const NavMesh *mesh, const BakeLift *lift, const Triangles *walls, const BakeSettings *settings)
{
    const NavLinks links = bake_lift_links(mesh, lift, walls, settings);
    CHECK(links.count == 1);
    return links.items[0];
}

/* Two floors lie beside the deck at its upper stop, and one of them may be a dead end. */
static void a_lift_leads_to_each_floor_beside_it(void)
{
    Triangles deck = {0}, walls = {0};
    add_floor(&deck, 0, 4, 0.2);
    NavPoly polys[] = {made_poly(5, 8, 0), made_poly(-3, -1, 9), made_poly(5, 20, 9)};
    const NavMesh mesh = {.polys = polys, .poly_count = COUNT(polys)};
    const BakeLift lift = {.stops = {{{2, 0.2, 4}}, {{2, 9, 4}}}, .deck = deck};
    const NavLinks links = bake_lift_links(&mesh, &lift, &walls, &SETTINGS);
    CHECK(links.count == 2);
    CHECK(links.items[0].end.v[0] == -1 && links.items[1].end.v[0] == 5);
    CHECK(links.items[0].start.v[0] == 5 && links.items[1].start.v[0] == 5 && links.items[1].start.v[1] == 0);
}

/* A floor that goes on under the deck keeps its polygon, and the bot waits on it beside the deck. */
static void nobody_waits_under_a_lift(void)
{
    Triangles deck = {0}, walls = {0};
    add_floor(&deck, 0, 4, 0.2); /* z from 0 to 8 */
    NavPoly polys[] = {made_poly(-9, 9, 0), made_poly(-8, -1, 9)};
    const NavMesh mesh = {.polys = polys, .poly_count = COUNT(polys)};
    const BakeLift lift = {.stops = {{{2, 0.2, 4}}, {{2, 9, 4}}}, .deck = deck};
    NavLink link = lift_link(&mesh, &lift, &walls, &SETTINGS);
    CHECK(fabs(fabs(link.start.v[0] - 2) - 2.655) < 0.01 && link.start.v[1] == 0 && fabs(link.start.v[2] - 4) < 0.1);
    CHECK(link.end.v[0] == -1 && link.end.v[1] == 9);
    /* A wall on one side of the deck leaves the other side. */
    add_wall(&walls, 4.1, 0, 5);
    link = lift_link(&mesh, &lift, &walls, &SETTINGS);
    CHECK(fabs(link.start.v[0] + 0.655) < 0.01);
    /* A lift that slides sweeps its whole way, so both ends lie outside of it. */
    const BakeLift slider = {.stops = {{{2, 0.2, 4}}, {{5, 0.2, 4}}}, .deck = deck};
    link = lift_link(&mesh, &slider, &(Triangles){0}, &SETTINGS);
    CHECK(fabs(link.start.v[0] + 0.655) < 0.01 && fabs(link.end.v[0] - 7.655) < 0.01);
    /* No floor beside the deck. */
    polys[0] = made_poly(0.5, 3.5, 0);
    REFUSED("a lift has no floor beside its deck", (void)lift_link(&mesh, &lift, &(Triangles){0}, &SETTINGS));
}

static void a_lift_that_waits_for_a_rider_goes_one_way(void)
{
    Triangles deck = {0}, walls = {0};
    add_floor(&deck, 0, 4, 0.2);
    NavPoly polys[] = {made_poly(5, 8, 0), made_poly(-8, -1, 9)};
    const NavMesh mesh = {.polys = polys, .poly_count = COUNT(polys)};
    for (int ridden = 0; ridden < 2; ridden++) {
        const BakeLift lift = {.stops = {{{2, 0.2, 4}}, {{2, 9, 4}}}, .deck = deck, .ridden = ridden};
        const NavLink link = lift_link(&mesh, &lift, &walls, &SETTINGS);
        CHECK(link.kind == NAV_LIFT && link.both == !ridden);
        CHECK(link.start.v[0] == 5 && link.start.v[1] == 0 && link.end.v[0] == -1 && link.end.v[1] == 9);
    }
}

static void no_bot_drops_into_the_way_of_a_lift(void)
{
    Triangles deck = {0};
    add_floor(&deck, 0, 4, 0.2);
    const BakeLift lift = {.stops = {{{2, 0.2, 4}}, {{2, 9, 4}}}, .deck = deck};
    NavLink rows[] = {{{{-1, 9, 4}}, {{1.5, 0, 4}}, NAV_DROP, false},   /* down the shaft */
                      {{{-1, 9, 4}}, {{-3, 0, 4}}, NAV_DROP, false},    /* beside it */
                      {{{-1, 20, 4}}, {{1.5, 14, 4}}, NAV_DROP, false}, /* to a floor over the lift */
                      {{{2, 1, 4}}, {{1.5, 0, 4}}, NAV_SHORE, true}};
    for (size_t i = 0; i < COUNT(rows); i++) {
        CHECK(bake_in_shaft(&rows[i], &lift, 1, &SETTINGS) == (i == 0));
    }
}

/* Two drops lead down a shaft. One is enough where nothing else leads down, and none where a drop beside the shaft does. */
static void a_drop_into_a_shaft_stays_where_it_is_the_only_way(void)
{
    NavPoly polys[] = {made_poly(-8, -1, 9), made_poly(-9, 9, 0)};
    NavLink beside[] = {{{{-2, 9, 4}}, {{-3, 0, 4}}, NAV_DROP, false}};
    NavLink down[] = {{{{-1, 9, 3}}, {{1.5, 0, 3}}, NAV_DROP, false}, {{{-1, 9, 5}}, {{1.5, 0, 5}}, NAV_DROP, false}};
    const NavLinks shaft = {down, COUNT(down), COUNT(down)};
    NavMesh mesh = {.polys = polys, .poly_count = COUNT(polys)};
    CHECK(bake_needed_links(&mesh, &shaft).count == 1);
    mesh.links = beside;
    mesh.link_count = 1;
    CHECK(bake_needed_links(&mesh, &shaft).count == 0);
}

static void the_level_says_which_lifts_go_one_way(void)
{
    Json *lifts = json_list();
    const char *const leaves[] = {"timed", "ridden"};
    for (int i = 0; i < 2; i++) {
        Json *stops = json_list(), *why = json_list();
        json_push(stops, json_floats((double[]){20 * i, 0, 0}, 3));
        json_push(stops, json_floats((double[]){20 * i, 9, 0}, 3));
        json_push(why, json_text(leaves[i]));
        json_push(why, json_text("timed"));
        json_push(lifts, JSON_NEW({"stops", stops}, {"leaves", why}));
    }
    NavLink links[] = {{{{2, 0, 0}}, {{2, 9, 0}}, NAV_LIFT, true}, {{{22, 0, 0}}, {{18, 9, 0}}, NAV_LIFT, true},
                       {{{20, 0, 0}}, {{20, 1, 0}}, NAV_JUMP, true}};
    NavMesh mesh = {.links = links, .link_count = COUNT(links)};
    lift_ways(&mesh, JSON_NEW({"lifts", lifts}));
    CHECK(links[0].both && !links[1].both && links[2].both);
    REFUSED("a lift link has no lift", lift_ways(&mesh, JSON_NEW({"lifts", json_list()})));
}

/* A balcony over a floor that goes on under it. The two have no open edges that face each other. */
static void a_pad_onto_a_balcony_gets_a_drop_off_it(void)
{
    Triangles areas = {0};
    BakeSettings settings = SETTINGS;
    settings.ledge = 0.4096;
    settings.drop = 40;
    add_floor(&areas, -9, 0, 10);
    add_floor(&areas, -20, 20, 0);
    NavPoly polys[] = {made_poly(-8, -0.4, 10), made_poly(-19, 19, 0)};
    NavLink pad[] = {{{{-15, 0, 4}}, {{-4, 10, 4}}, NAV_TELEPORTER, false}};
    NavMesh mesh = {.polys = polys, .poly_count = COUNT(polys)};
    CHECK(bake_perch_drops(&mesh, &areas, &settings).count == 0); /* nobody gets up there */
    mesh.links = pad;
    mesh.link_count = 1;
    const NavLinks drops = bake_perch_drops(&mesh, &areas, &settings), needed = bake_needed_links(&mesh, &drops);
    CHECK(drops.count > 0 && needed.count == 1);
    for (size_t i = 0; i < drops.count; i++) {
        const NavLink *link = &drops.items[i];
        const double *end = link->end.v;
        CHECK(link->kind == NAV_DROP && !link->both && link->start.v[1] == 10 && end[1] == 0);
        CHECK(end[0] > 1 || end[0] < -9 || end[2] > 8 || end[2] < 0);
    }
}

TestList falls_tests(void)
{
    static const Test tests[] = {
        {"a_floor_under_a_cliff_with_no_way_back_is_refused", a_floor_under_a_cliff_with_no_way_back_is_refused},
        {"a_slot_between_a_cliff_and_a_pier_catches_nobody", a_slot_between_a_cliff_and_a_pier_catches_nobody},
        {"a_place_in_the_face_of_the_cliff_is_no_landing", a_place_in_the_face_of_the_cliff_is_no_landing},
        {"no_bot_drops_into_a_kill_box", no_bot_drops_into_a_kill_box},
        {"no_bot_drops_through_a_floor", no_bot_drops_through_a_floor},
        {"a_link_needs_room_for_the_whole_body", a_link_needs_room_for_the_whole_body},
        {"a_long_ledge_has_links_beside_a_post", a_long_ledge_has_links_beside_a_post},
        {"nobody_waits_under_a_lift", nobody_waits_under_a_lift},
        {"no_bot_drops_into_the_way_of_a_lift", no_bot_drops_into_the_way_of_a_lift},
        {"a_drop_into_a_shaft_stays_where_it_is_the_only_way", a_drop_into_a_shaft_stays_where_it_is_the_only_way},
        {"a_pad_onto_a_balcony_gets_a_drop_off_it", a_pad_onto_a_balcony_gets_a_drop_off_it},
        {"the_level_says_which_lifts_go_one_way", the_level_says_which_lifts_go_one_way},
        {"a_lift_leads_to_each_floor_beside_it", a_lift_leads_to_each_floor_beside_it},
        {"a_lift_that_waits_for_a_rider_goes_one_way", a_lift_that_waits_for_a_rider_goes_one_way},
        {"a_shaft_that_takes_no_body_is_no_fall", a_shaft_that_takes_no_body_is_no_fall},
        {"a_lower_surface_of_the_same_water_is_no_fall", a_lower_surface_of_the_same_water_is_no_fall},
    };
    return (TestList){tests, COUNT(tests)};
}
