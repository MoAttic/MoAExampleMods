/* Levels: collision, sight, the navmesh with its seeds, and the poses of a figure. */
#include <math.h>

#include "core/collision.h"
#include "core/hold.h"
#include "core/level.h"
#include "core/navmesh.h"
#include "core/seeds.h"
#include "core/sight.h"
#include "test.h"

static Triangle flat(double x, double z, double y, int surface)
{
    return (Triangle){{{{x, y, z}}, {{x, y, z + 4}}, {{x + 4, y, z}}}, surface};
}

static void equal_corners_become_one_vertex(void)
{
    Triangles made = {0};
    PUSH(&made, flat(0, 0, 0, 0));
    PUSH(&made, (Triangle){{{{4, -0.0, 0}}, {{0, 0, 4}}, {{4, 0, 4}}}, 2});
    Bytes file = collision_write_triangles(&made);
    CHECK(file.size == 16 + 4 * 12 + 2 * 14 && file.size % 4 == 0);
    Soup soup = collision_read(file);
    CHECK(soup.point_count == 4 && soup.face_count == 2 && soup.surfaces[1] == 2 && soup.faces[1].corner[0] == 2);
    REFUSED("cut short", (void)collision_read(cut(file, 0, file.size - 4)));
    REFUSED("no MTLM", (void)collision_read(bytes_text("MTLX000000000000")));
}

static void a_triangle_answers_its_height_only_where_it_reaches(void)
{
    const Vec slope[3] = {{{0, 0, 0}}, {{0, 0, 4}}, {{4, 4, 0}}};
    double height;
    CHECK(triangle_over(slope, 1, 1, 1e-4, &height) && height == 1);
    CHECK(!triangle_over(slope, 3, 3, 1e-4, &height));
    CHECK(triangle_normal(slope).v[1] > 0 && is_floor(slope, 46) && !is_floor(slope, 44));
}

static void a_line_is_blocked_by_what_it_crosses(void)
{
    Triangles solid = {0};
    PUSH(&solid, flat(0, 0, 1, 0));
    CHECK(sight_blocked(&solid, (Vec){{1, 2, 1}}, (Vec){{1, 0, 1}}));
    CHECK(!sight_blocked(&solid, (Vec){{1, 2, 1}}, (Vec){{1, 1.5, 1}}) && !sight_blocked(&solid, (Vec){{3, 2, 3}}, (Vec){{3, 0, 3}}));
}

static void put_words(Buffer *out, const uint32_t *words, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        put_le32(out, words[i]);
    }
}

/* A row of square floors of 10 m along x, each with its area, and links between the middles of two of them. */
static Bytes made_tile(const int *areas, size_t squares, const NavLink *links, size_t link_count)
{
    Buffer out = {0};
    const uint32_t head[] = {0x444E4156, 7, 0, 0, 0, 0, (uint32_t)(squares + link_count), (uint32_t)(4 * squares), 0, 0, 0, 0, 0,
                             (uint32_t)link_count, (uint32_t)squares};
    put_words(&out, head, COUNT(head));
    put_zeros(&out, 100 - out.size);
    for (size_t i = 0; i < 4 * squares; i++) {
        double x = 10 * (double)(i / 4) + (i % 4 == 1 || i % 4 == 2 ? 0 : 10), z = i % 4 >= 2 ? 10 : 0;
        put_f32(&out, x);
        put_f32(&out, 0);
        put_f32(&out, z);
    }
    for (size_t i = 0; i < squares + link_count; i++) {
        put_le32(&out, 0);
        for (size_t k = 0; k < 6; k++) {
            put_le16(&out, i < squares && k < 4 ? (unsigned)(4 * i + k) : 0);
        }
        put_zeros(&out, 12 + 2); /* no square has a neighbour */
        put_u8(&out, 4);
        put_u8(&out, (unsigned)(i < squares ? areas[i] : links[i - squares].kind));
    }
    for (size_t i = 0; i < link_count; i++) {
        for (int k = 0; k < 6; k++) {
            put_f32(&out, k < 3 ? links[i].start.v[k] : links[i].end.v[k - 3]);
        }
        put_f32(&out, 1);
        put_le16(&out, (unsigned)(squares + i));
        put_u8(&out, links[i].both);
        put_zeros(&out, 5);
    }
    return bytes_of(&out);
}

static void a_tile_gives_its_floors_and_ways(void)
{
    const int areas[] = {NAV_WALK, NAV_SWIM, NAV_WALK};
    const NavLink links[] = {{{{5, 0, 5}}, {{15, 0, 5}}, NAV_SHORE, true}, {{{5, 0, 5}}, {{25, 0, 5}}, NAV_DROP, false}};
    NavMesh mesh = nav_read_tile(made_tile(areas, 3, links, 2));
    CHECK(mesh.poly_count == 3 && mesh.link_count == 2 && mesh.links[1].kind == NAV_DROP && !mesh.links[1].both);
    Vec at;
    CHECK(nav_snap(&mesh, (Vec){{24, 1.5, 3}}, 0, &at) == 2 && at.v[1] == 0 && at.v[0] == 24);
    CHECK(nav_snap(&mesh, (Vec){{24, 2.5, 3}}, 0, &at) == -1 && nav_snap(&mesh, (Vec){{24, 0, 3}}, NAV_SWIM, &at) == -1);
    CHECK(nav_snap(&mesh, (Vec){{-0.5, 0, 3}}, 0, &at) == 0 && at.v[0] == 0);
    const uint8_t *steps = nav_steps(&mesh);
    uint8_t found[3] = {[1] = 1};
    nav_reach(steps, 3, found, false);
    CHECK(found[0] && found[2]);
    uint8_t back[3] = {[2] = 1};
    nav_reach(steps, 3, back, false);
    CHECK(!back[0] && !back[1]);
    nav_check_swim(&mesh, steps);
    mesh = nav_read_tile(made_tile(areas, 3, links + 1, 1));
    REFUSED("no way out", nav_check_swim(&mesh, nav_steps(&mesh)));
    REFUSED("no Detour tile", (void)nav_read_tile(bytes_text("this is no tile of any version at all, and it is long enough to be read "
                                                             "as one by a reader that does not look.....")));
}

static const char *seed_rows(int count, double apart)
{
    const char *out = "";
    for (int i = 0; i < count; i++) {
        out = text("%s%s{\"list\": \"starts\", \"number\": 0, \"move\": [%g, 0, %g]}", out, i ? ", " : "", apart * (i % 5), apart * (i / 5));
    }
    return out;
}

static SeededLevel place_seeds(const NavMesh *mesh, const char *starts)
{
    const Json *level = json_read(bytes_text("{\"starts\": [{\"position\": [1, 0.2, 1], \"yaw\": 1.5}], \"pickups\": [], \"instances\": []}"),
                                  "level");
    const char *seeds = text("{\"schema\": \"modinstaller.nav-seeds/1\", \"kill\": [], \"starts\": [%s], \"items\": [{\"list\": \"starts\", "
                             "\"number\": 0, \"kind\": \"weapon\", \"seconds\": 30}], \"points\": []}",
                             starts);
    /* the ground lies 0.25 m over the polygons, which are coarse */
    const Vec corner[] = {{{-1, 0.25, -1}}, {{-1, 0.25, 11}}, {{31, 0.25, -1}}, {{31, 0.25, 11}}};
    Triangles ground = {0};
    PUSH(&ground, (Triangle){{corner[0], corner[1], corner[2]}, 0});
    PUSH(&ground, (Triangle){{corner[2], corner[1], corner[3]}, 0});
    Soup soup = collision_read(collision_write_triangles(&ground));
    return seeds_place(level, mesh, &soup, seeds_read(bytes_text(seeds)));
}

static void seeds_become_starts_on_the_floor(void)
{
    const int areas[] = {NAV_WALK, NAV_WALK, NAV_WALK};
    NavMesh mesh = nav_read_tile(made_tile(areas, 1, nullptr, 0));
    mesh.polys[0].verts[0].v[0] = mesh.polys[0].verts[3].v[0] = 30; /* one floor of 30 by 10 m */
    SeededLevel made = place_seeds(&mesh, seed_rows(10, 5));
    const Json *starts = json_get(made.spawns, "starts");
    double at[3];
    json_numbers(json_get(starts->items[1], "position"), at, 3);
    CHECK(starts->count == 10 && at[0] == 6 && at[1] == 0.25 && at[2] == 1 && json_get_number(starts->items[1], "yaw") == -1.64159);
    CHECK(json_get(made.waypoints, "points")->count == 1);
    REFUSED("closer than", (void)place_seeds(&mesh, seed_rows(10, 1)));
    REFUSED("8 are needed", (void)place_seeds(&mesh, seed_rows(5, 5)));
    REFUSED("no floor within", (void)place_seeds(&mesh, seed_rows(10, 9)));
    NavMesh parted = nav_read_tile(made_tile(areas, 3, nullptr, 0));
    REFUSED("has no way to", (void)place_seeds(&parted, seed_rows(10, 5)));
}

static void a_placed_object_turns_z_over(void)
{
    Matrix matrix = level_placement((Vec){{100, 50, 10}}, (Vec){{1, 1, 1}}, yaw_quat(0), 0.02);
    Vec at = matrix_apply(&matrix, (Vec){{0, 0, 50}}); /* one metre up in the object */
    CHECK(fabs(at.v[0] - 2) < 1e-12 && fabs(at.v[1] - 2) < 1e-12 && fabs(at.v[2] + 0.2) < 1e-12);
    CHECK(level_heading(0) == 0 && !signbit(level_heading(0)) && fabs(level_heading(32767) + M_PI) < 1e-4);
}

/* A figure of a chest with two arms of two bones, whose hands hang down. */
static const char *const NAMES[] = {"chest", "upper_arm_r", "forearm_r", "hand_r", "upper_arm_l", "forearm_l", "hand_l"};
static const int PARENTS[] = {-1, 0, 1, 2, 0, 4, 5};

static void a_held_weapon_stays_on_the_line_of_fire(void)
{
    Place rest[7];
    static const double at[7][3] = {{0, 1.4, 0}, {-0.2, 0, 0}, {0, -0.3, 0}, {0, -0.3, 0}, {0.2, 0, 0}, {0, -0.3, 0}, {0, -0.3, 0}};
    for (size_t i = 0; i < 7; i++) {
        rest[i] = (Place){{{at[i][0], at[i][1], at[i][2]}}, NO_TURN};
    }
    Bones bones = {NAMES, PARENTS, 7, rest};
    Hold hold = {.grip = {{0, -0.3, 0.5}}, .foregrip = {{0.2, 0, 0.3}}, .bend = {{0.2, -1, -0.6}}, .fingers = {{{0, 0, 1}}, {{-1, 0, 0.4}}},
                 .palms = {{{0, -0.08, 0}}, {{0, -0.08, 0}}}};
    Place turned[7];
    memcpy(turned, rest, sizeof rest);
    turned[0].turn = quat_unit((Quat){{0, 0.3, 0, 1}}); /* the clip twists the chest */
    const Place *held = hold_pose(&hold, &bones, turned), *now = world_of(PARENTS, held, 7);
    Vec palm = vec_add(now[3].at, quat_rotate(now[3].turn, hold.palms[RIGHT]));
    Vec want = vec_add(now[1].at, vec_scaled(hold.grip, 0.6)), fingers = quat_rotate(now[3].turn, (Vec){{0, -1, 0}});
    CHECK(vec_apart(palm, want) < 1e-6 && fingers.v[2] > 0.9999);
    CHECK(fabs(vec_apart(now[1].at, now[2].at) - 0.3) < 1e-9 && fabs(vec_apart(now[2].at, now[3].at) - 0.3) < 1e-9);
    double lean = 2 * atan2(now[0].turn.v[1], now[0].turn.v[3]) * 180 / M_PI;
    CHECK(lean > 0 && lean <= 12);
}

TestList level_tests(void)
{
    static const Test tests[] = {
        {"equal_corners_become_one_vertex", equal_corners_become_one_vertex},
        {"a_triangle_answers_its_height_only_where_it_reaches", a_triangle_answers_its_height_only_where_it_reaches},
        {"a_line_is_blocked_by_what_it_crosses", a_line_is_blocked_by_what_it_crosses},
        {"a_tile_gives_its_floors_and_ways", a_tile_gives_its_floors_and_ways},
        {"seeds_become_starts_on_the_floor", seeds_become_starts_on_the_floor},
        {"a_placed_object_turns_z_over", a_placed_object_turns_z_over},
        {"a_held_weapon_stays_on_the_line_of_fire", a_held_weapon_stays_on_the_line_of_fire},
    };
    return (TestList){tests, COUNT(tests)};
}
