/* How far the baked floor keeps from walls and from ledges, on ground made in code. Places are metres. */
#include <math.h>

#include "bake.h"
#include "core/image.h"
#include "recast.h"
#include "test.h"

int test_failures;

static const float CELL = 0.1024f, RADIUS = 0.8192f, REACH = 1.1264f, LEDGE = 0.4096f;
static const double DEEP = 12; /* z of every ground goes from 0 to it */

typedef struct {
    float points[96];
    int triangles[96];
    unsigned char areas[32];
    int point_count, triangle_count;
} Ground;

/* A sheet over the whole depth between two edges, each an x and a height. */
static void add_sheet(Ground *out, double x0, double y0, double x1, double y1, unsigned char area)
{
    const double corner[4][3] = {{x0, y0, 0}, {x0, y0, DEEP}, {x1, y1, DEEP}, {x1, y1, 0}};
    static const int order[] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) {
        out->triangles[3 * out->triangle_count + i] = out->point_count + order[i];
    }
    for (int i = 0; i < 12; i++) {
        out->points[3 * out->point_count + i] = (float)corner[i / 3][i % 3];
    }
    out->areas[out->triangle_count] = out->areas[out->triangle_count + 1] = area;
    out->triangle_count += 2;
    out->point_count += 4;
}

static void keep(const unsigned char *tile, size_t size, void *context) { put(context, tile, size); }

/* Bakes the ground. False when no floor is left. */
static bool bake(const Ground *ground, NavMesh *out)
{
    const RecastInput input = {.cell = CELL, .cell_height = 0.0512f, .height = 3.6864f, .climb = 0.6144f, .radius = RADIUS, .reach = REACH, .ledge = LEDGE,
                               .points = ground->points, .triangles = ground->triangles, .areas = ground->areas,
                               .point_count = ground->point_count, .triangle_count = ground->triangle_count};
    Buffer tile = {0};
    const char *failed = recast_tile(&input, keep, &tile);
    if (failed) {
        printf("Recast makes no %s\n", failed);
        return false;
    }
    *out = nav_read_tile(bytes_of(&tile));
    return true;
}

/* Bakes the ground and gives the least and the greatest x of its floor of one area at a height. False when no floor is left. */
static bool floor_between(const Ground *ground, int area, double height, double out[static 2])
{
    NavMesh mesh;
    out[0] = INFINITY;
    out[1] = -INFINITY;
    if (!bake(ground, &mesh)) return false;
    for (size_t i = 0; i < mesh.poly_count; i++) {
        for (size_t k = 0; k < mesh.polys[i].count; k++) {
            const double *at = mesh.polys[i].verts[k].v;
            if (mesh.polys[i].area == area && fabs(at[1] - height) < 0.3) {
                out[0] = fmin(out[0], at[0]);
                out[1] = fmax(out[1], at[0]);
            }
        }
    }
    return out[0] < out[1];
}

static bool near(double value, double wanted) { return fabs(value - wanted) <= 3 * (double)CELL; }

static void the_floor_keeps_more_from_a_wall_than_from_a_ledge(void)
{
    double x[2];
    Ground ground = {0};
    add_sheet(&ground, 0, 5, 20, 5, NAV_WALK);
    add_sheet(&ground, 0, 5, 0, 12, 0);  /* a wall at x 0 */
    add_sheet(&ground, 20, 0, 20, 5, 0); /* a cliff at x 20 */
    add_sheet(&ground, 20, 0, 40, 0, NAV_WALK);
    CHECK(floor_between(&ground, NAV_WALK, 5, x) && near(x[0], REACH) && near(x[1], 20 - (double)LEDGE));
    CHECK(floor_between(&ground, NAV_WALK, 0, x) && near(x[0], 20 + (double)REACH)); /* the cliff is a wall for the floor under it */
}

static void a_slope_too_steep_to_walk_is_a_wall(void)
{
    double x[2];
    Ground ground = {0};
    add_sheet(&ground, 0, 0, 20, 0, NAV_WALK);
    add_sheet(&ground, 20, 0, 24, 6, 0);
    CHECK(floor_between(&ground, NAV_WALK, 0, x) && near(x[1], 20 - (double)REACH));
}

static void a_step_is_no_wall(void)
{
    double x[2];
    Ground ground = {0};
    add_sheet(&ground, 0, 0, 10, 0, NAV_WALK);
    add_sheet(&ground, 10, 0, 10, 0.5, 0);
    add_sheet(&ground, 10, 0.5, 20, 0.5, NAV_WALK);
    CHECK(floor_between(&ground, NAV_WALK, 0.25, x) && near(x[0], REACH) && near(x[1], 20 - (double)REACH)); /* nothing lies past both ends */
}

/* A body goes along a catwalk of two metres over a floor and along a ledge as wide before a wall. It does not fit between two walls as far
 * apart, nor on a catwalk over nothing, where the game raises a wall on each side. */
static void a_catwalk_stays_and_a_slit_goes(void)
{
    double x[2];
    Ground walk = {0}, slit = {0}, shelf = {0}, bridge = {0};
    add_sheet(&walk, -10, 0, 12, 0, NAV_WALK);
    add_sheet(&shelf, 0, 5, 2.1, 5, NAV_WALK);
    add_sheet(&shelf, 0, 0, 0, 12, 0);
    add_sheet(&shelf, 0, 0, 12, 0, NAV_WALK);
    CHECK(floor_between(&shelf, NAV_WALK, 5, x));
    add_sheet(&bridge, 0, 5, 2.2, 5, NAV_WALK);
    CHECK(!floor_between(&bridge, NAV_WALK, 5, x));
    add_sheet(&walk, 0, 5, 2.2, 5, NAV_WALK);
    CHECK(floor_between(&walk, NAV_WALK, 5, x) && x[0] > 0.3 && x[1] < 1.9);
    add_sheet(&slit, 0, 5, 2.2, 5, NAV_WALK);
    add_sheet(&slit, 0, 5, 0, 12, 0);
    add_sheet(&slit, 2.2, 5, 2.2, 12, 0);
    CHECK(!floor_between(&slit, NAV_WALK, 5, x));
}

/* The ground beside a pool is level with the water. A swimmer hangs under the surface and keeps from the bank, and who walks does not. From a
 * beach he walks on into the water. */
static void a_swimmer_keeps_from_the_bank_of_deep_water(void)
{
    for (int beach = 0; beach < 2; beach++) {
        double x[2];
        Ground pool = {0};
        add_sheet(&pool, -12, 0, 0, 0, NAV_WALK);
        add_sheet(&pool, 0, 0, 20, 0, NAV_SWIM);
        if (beach) {
            add_sheet(&pool, 0, -0.55, 20, -6, 0);
        } else {
            add_sheet(&pool, 0, -5, 0, 0, 0);
            add_sheet(&pool, 0, -5, 20, -5, 0);
        }
        CHECK(floor_between(&pool, NAV_WALK, 0, x) && near(x[1], 0));
        CHECK(floor_between(&pool, NAV_SWIM, 0, x) && near(x[0], beach ? 0 : REACH));
    }
}

/* Whether a polygon of the baked floor lies on both sides of an x. */
static bool floor_over(const Ground *ground, double x)
{
    NavMesh mesh;
    if (!bake(ground, &mesh)) return false;
    for (size_t i = 0; i < mesh.poly_count; i++) {
        double low = INFINITY, high = -INFINITY;
        for (size_t k = 0; k < mesh.polys[i].count; k++) {
            low = fmin(low, mesh.polys[i].verts[k].v[0]);
            high = fmax(high, mesh.polys[i].verts[k].v[0]);
        }
        if (low < x && high > x) return true;
    }
    return false;
}

/* A ramp goes up from x 0 through a door at x 10, where its floor is at height 5. A fighter is 3.69 high. Under a door of 4.0 his head meets the
 * lintel while he still stands above it, and under one of 4.6 it does not. Through the same low door on level floor he goes. */
static void a_head_meets_the_lintel_of_a_door_down_a_ramp(void)
{
    static const double before = 10.9; /* a body that stands there reaches into the door */
    for (int high = 0; high < 2; high++) {
        const double lintel = high ? 4.6 : 4.0;
        Ground ramp = {0}, level = {0};
        add_sheet(&ramp, 0, 0, 20, 10, NAV_WALK);
        add_sheet(&ramp, 10, 5 + lintel, 10, 16, 0);
        CHECK(floor_over(&ramp, before) == (high == 1));
        add_sheet(&level, 0, 5, 20, 5, NAV_WALK);
        add_sheet(&level, 10, 5 + lintel, 10, 16, 0);
        CHECK(floor_over(&level, before));
    }
}

int main(void)
{
    static const Test tests[] = {
        {"the_floor_keeps_more_from_a_wall_than_from_a_ledge", the_floor_keeps_more_from_a_wall_than_from_a_ledge},
        {"a_slope_too_steep_to_walk_is_a_wall", a_slope_too_steep_to_walk_is_a_wall},
        {"a_step_is_no_wall", a_step_is_no_wall},
        {"a_catwalk_stays_and_a_slit_goes", a_catwalk_stays_and_a_slit_goes},
        {"a_swimmer_keeps_from_the_bank_of_deep_water", a_swimmer_keeps_from_the_bank_of_deep_water},
        {"a_head_meets_the_lintel_of_a_door_down_a_ramp", a_head_meets_the_lintel_of_a_door_down_a_ramp},
    };
    for (volatile size_t i = 0; i < COUNT(tests); i++) {
        jmp_buf trap;
        fail_trap = &trap;
        if (!setjmp(trap)) {
            tests[i].run();
        } else {
            printf("%s was refused: %s\n", tests[i].name, fail_message);
            test_failures++;
        }
        fail_trap = nullptr;
        mem_free_all();
    }
    printf("%zu tests, %d failures\n", COUNT(tests), test_failures);
    return test_failures != 0;
}
