/* Levels: collision, sight, the navmesh with its seeds, the pictures of the scenery and the poses of a figure. */
#include <math.h>

#include "core/assets.h"
#include "core/collision.h"
#include "core/files.h"
#include "core/hold.h"
#include "core/level.h"
#include "core/level_view.h"
#include "core/navmesh.h"
#include "core/schema.h"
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
    CHECK(nav_snap(&mesh, (Vec){{-1.6, 0, 3}}, 0, &at) == 0 && at.v[0] == 0);
    CHECK(nav_snap(&mesh, (Vec){{-1.8, 0, 3}}, 0, &at) == -1);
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

/* The game refuses the area id 6, a lift, and any that it does not know. */
static void a_link_that_no_arena_has_is_refused(void)
{
    static const int kinds[] = {0, 1, 2, 6, 8, 9, 10};
    const int areas[] = {NAV_WALK, NAV_WALK};
    for (size_t i = 0; i < COUNT(kinds); i++) {
        const NavLink link = {{{5, 0, 5}}, {{15, 0, 5}}, kinds[i], true};
        REFUSED("no arena has such a link", (void)nav_read_tile(made_tile(areas, 2, &link, 1)));
    }
}

/* Every navmesh that goes into the program. Its reader refuses a lift link. */
static void no_tracked_navmesh_holds_a_lift_link(void)
{
    enum { TILE = 140 };
    size_t count = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        const ZipFile *file = &assets()->items[i];
        if (strstr(file->name, "/navmesh.bin")) {
            CHECK(nav_read_tile(cut(file->data, TILE, file->data.size)).poly_count > 0);
            count++;
        }
    }
    CHECK(count == 44);
}

/* The members that the game refuses are no part of the schema, which every pack is held to. */
static void a_level_holds_no_moving_part(void)
{
    static const char *const refused[] = {"lifts", "ladders", "teleporters", "springs"};
    static const char form[] = "{\"schema\": \"motech.level/1\", \"name\": \"yard\", \"geometry\": \"levels/demo/yard/level.glb\", "
                               "\"collision\": \"levels/demo/yard/collision.bin\", \"surfaces\": [{\"solid\": true%s}], \"starts\": [], "
                               "\"instances\": [], \"pickups\": []}";
    const Json *schema = schema_load("motech.level/1");
    Json *level = json_read(bytes_text(text(form, "")), "level");
    schema_check(level, schema, "level.json");
    for (size_t i = 0; i < COUNT(refused); i++) {
        Json *more = json_copy(level);
        json_set(more, refused[i], json_list());
        REFUSED(refused[i], schema_check(more, schema, "level.json"));
    }
    REFUSED("climb", schema_check(json_read(bytes_text(text(form, ", \"climb\": true")), "level"), schema, "level.json"));
}

static const char *seed_rows(int count, double apart)
{
    const char *out = "";
    for (int i = 0; i < count; i++) {
        out = text("%s%s{\"list\": \"starts\", \"number\": 0, \"move\": [%g, 0, %g]}", out, i ? ", " : "", apart * (i % 5), apart * (i / 5));
    }
    return out;
}

static SeededLevel place_capture_on(const NavMesh *mesh, const char *starts, const char *capture)
{
    static const char rows[] = "{\"starts\": [{\"position\": [1, 0.2, 1], \"yaw\": 1.5}], \"pickups\": [], \"instances\": [], \"surfaces\": [{\"solid\": true}]}";
    const Json *level = json_read(bytes_text(rows), "level");
    const char *seeds = text("{\"schema\": \"modinstaller.nav-seeds/1\", \"kill\": [], \"starts\": [%s], \"items\": [{\"list\": \"starts\", "
                             "\"number\": 0, \"move\": [0, 0.3, 0], \"kind\": \"weapon\", \"seconds\": 30}], \"points\": []%s}",
                             starts, capture);
    /* the ground lies 0.25 m over the polygons, which are coarse */
    const Vec corner[] = {{{-1, 0.25, -1}}, {{-1, 0.25, 11}}, {{31, 0.25, -1}}, {{31, 0.25, 11}}};
    Triangles ground = {0};
    PUSH(&ground, (Triangle){{corner[0], corner[1], corner[2]}, 0});
    PUSH(&ground, (Triangle){{corner[2], corner[1], corner[3]}, 0});
    Soup soup = collision_read(collision_write_triangles(&ground));
    return seeds_place(level, mesh, &soup, seeds_read(bytes_text(seeds)));
}

static SeededLevel place_seeds(const NavMesh *mesh, const char *starts) { return place_capture_on(mesh, starts, ""); }

/* A flag or a base that stands dx and dz metres from the first start of the level. */
static const char *capture_seed(double dx, double dz)
{
    return text("{\"list\": \"starts\", \"number\": 0, \"move\": [%g, 0, %g]}", dx, dz);
}

static void a_flag_and_its_bases_stand_on_the_floor(void)
{
    const int areas[] = {NAV_WALK};
    NavMesh mesh = nav_read_tile(made_tile(areas, 1, nullptr, 0));
    mesh.polys[0].verts[0].v[0] = mesh.polys[0].verts[3].v[0] = 30;
    const char *both = text(", \"flag\": %s, \"bases\": [%s, %s]", capture_seed(10, 4), capture_seed(2, 2), capture_seed(18, 2));
    const Json *spawns = place_capture_on(&mesh, seed_rows(10, 5), both).spawns;
    CHECK(json_get(spawns, "bases")->count == 2);
    double at[3];
    json_numbers(json_get(json_get(spawns, "flag"), "position"), at, 3);
    CHECK(at[0] == 11 && at[1] == 0.25 && at[2] == 5);
    schema_check(spawns, schema_load("motech.spawns/1"), "spawns");
    CHECK(!json_find(place_seeds(&mesh, seed_rows(10, 5)).spawns, "flag"));
    const char *lone_flag = text(", \"flag\": %s", capture_seed(10, 4));
    REFUSED("a flag needs bases", (void)place_capture_on(&mesh, seed_rows(10, 5), lone_flag));
    const char *lone_base = text(", \"bases\": [%s]", capture_seed(10, 4));
    REFUSED("a flag needs bases", (void)place_capture_on(&mesh, seed_rows(10, 5), lone_base));
    const char *near = text(", \"flag\": %s, \"bases\": [%s]", capture_seed(10, 4), capture_seed(12, 4));
    REFUSED("would score at once", (void)place_capture_on(&mesh, seed_rows(10, 5), near));
}

/* A pit half dry and half under 4 m of water. The box of a seed in the dry half stays low. */
static void a_kill_box_covers_the_water_over_its_floor(void)
{
    static const char form[] = "{\"starts\": [{\"position\": [1, 0.2, 1], \"yaw\": 0}], \"surfaces\": [{\"solid\": true}, "
                               "{\"solid\": true, \"water_y\": 4}]}";
    const Json *level = json_read(bytes_text(form), "level"), *seeds = json_read(bytes_text("[{\"list\": \"starts\", \"number\": 0}]"), "seeds");
    const Vec far[] = {{{4, 0, 0}}, {{0, 0, 4}}, {{4, 0, 4}}};
    for (int wet = 0; wet < 2; wet++) {
        Triangles pit = {0};
        PUSH(&pit, flat(0, 0, 0, wet));
        PUSH(&pit, (Triangle){{far[0], far[1], far[2]}, !wet});
        Soup soup = collision_read(collision_write_triangles(&pit));
        double low[3], high[3];
        const Json *box = seeds_kill_boxes(level, &soup, seeds)->items[0];
        json_numbers(json_get(box, "low"), low, 3);
        json_numbers(json_get(box, "high"), high, 3);
        CHECK(low[0] == 0 && low[1] == -1 && low[2] == 0 && high[0] == 4 && high[1] == (wet ? 5.5 : 1.5) && high[2] == 4);
    }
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

/* The ground may miss a polygon by 0.7 m, and the game looks up only 0.5 m from a place on that ground. */
static void a_place_that_the_game_does_not_find_is_refused(void)
{
    static const double heights[] = {0.7, 0.9}; /* of the polygons, over ground at 0.25 */
    const int areas[] = {NAV_WALK};
    const char *starts = "";
    for (int i = 0; i < 10; i++) {
        starts = text("%s%s{\"list\": \"starts\", \"number\": 0, \"move\": [%d, 0.8, %d]}", starts, i ? ", " : "", 5 * (i % 5), 5 * (i / 5));
    }
    for (size_t i = 0; i < COUNT(heights); i++) {
        NavMesh mesh = nav_read_tile(made_tile(areas, 1, nullptr, 0));
        mesh.polys[0].verts[0].v[0] = mesh.polys[0].verts[3].v[0] = 30;
        for (int k = 0; k < 4; k++) {
            mesh.polys[0].verts[k].v[1] = heights[i];
        }
        if (i) {
            REFUSED("too far under the navmesh for the game", (void)place_seeds(&mesh, starts));
        } else {
            CHECK(json_get(place_seeds(&mesh, starts).spawns, "starts")->count == 10);
        }
    }
}

static void a_placed_object_turns_z_over(void)
{
    Matrix matrix = level_placement((Vec){{100, 50, 10}}, (Vec){{1, 1, 1}}, yaw_quat(0), 0.02);
    Vec at = matrix_apply(&matrix, (Vec){{0, 0, 50}}); /* one metre up in the object */
    CHECK(fabs(at.v[0] - 2) < 1e-12 && fabs(at.v[1] - 2) < 1e-12 && fabs(at.v[2] + 0.2) < 1e-12);
    CHECK(level_heading(0) == 0 && !signbit(level_heading(0)) && fabs(level_heading(32767) + M_PI) < 1e-4);
}

/* One triangle in the first texture of a bank. */
static Batch made_batch(void)
{
    static Corner corners[] = {{.normal = {{0, 0, 1}}}, {.position = {{1, 0, 0}}, .normal = {{0, 0, 1}}},
                               {.position = {{0, 1, 0}}, .normal = {{0, 0, 1}}}};
    static Face face = {{0, 1, 2}};
    return (Batch){.corners = corners, .corner_count = COUNT(corners), .faces = {&face, 1, 1}, .colour = {255, 255, 255, 255}};
}

/* The triangle runs from 0 to 100 along x and up, and lies flat on z. Its box may be any larger one and never a smaller one. */
static void a_row_holds_its_mesh_in_a_box_of_any_size(void)
{
    Batch batch = made_batch();
    Batches batches = {&batch, 1, 1};
    Matrix matrix = level_placement((Vec){{100, 50, 10}}, (Vec){{100, 100, 100}}, NO_TURN, 0.02);
    double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
    for (size_t i = 0; i < batch.corner_count; i++) {
        Vec at = matrix_apply(&matrix, batch.corners[i].position);
        for (int k = 0; k < 3; k++) {
            double value = (at.v[k] - matrix.v[k][3]) / 0.02 * (k == 2 ? -1 : 1);
            low[k] = fmin(low[k], value);
            high[k] = fmax(high[k], value);
        }
    }
    const double tight[] = {low[0], low[1], low[2], high[0], high[1], high[2]};
    CHECK(level_holds(&matrix, tight, 1, &batches, 0.02));
    for (int k = 0; k < 6; k++) {
        double box[6];
        memcpy(box, tight, sizeof box);
        box[k] += k < 3 ? -500 : 500;
        CHECK(level_holds(&matrix, box, 1, &batches, 0.02));
        box[k] = tight[k] + (k < 3 ? 5 : -5);
        CHECK(!level_holds(&matrix, box, 1, &batches, 0.02));
        CHECK(level_holds(&matrix, box, 7, &batches, 0.02));
    }
    Batches none = {0};
    CHECK(!level_holds(&matrix, tight, 1, &none, 0.02));
}

/* Four stone pictures whose header names two game frames for each, on a wall that stands still and on water that runs. */
static void a_wall_names_its_picture_and_water_runs_through_all(void)
{
    static const uint8_t head[] = {1, 2, 1, 1}, picks[] = {0, 0}, colour[] = {0xF8, 0x01};
    Bytes picture = {picks, sizeof picks};
    Source source = made_source();
    source.data = SET(SET({head, sizeof head}, SET(picture, picture, picture, picture), SET({colour, sizeof colour})));
    Pack pack = pack_new("demo", &source, "demo", "1");
    LevelPictures pictures = {.pack = &pack, .bank = spans(source.data, 0)};
    Batch batch = made_batch();
    CHECK(level_picture_add(&pictures, &batch));
    PlacedObjects placed = {0};
    static const int shown[] = {2, RUNS_THROUGH};
    for (size_t i = 0; i < COUNT(shown); i++) {
        PUSH(&placed, (PlacedObject){.object = 7, .variation = shown[i], .batches = {&batch, 1, 1},
                                     .matrix = level_placement((Vec){{(double)i, 0, 0}}, (Vec){{1, 1, 1}}, NO_TURN, 1)});
    }
    Bytes blob;
    const Json *file = glb_parts(level_glb(&placed, &pictures), &blob), *nodes = json_get(file, "nodes");
    CHECK(json_get(file, "meshes")->count == 1 && json_get(file, "materials")->count == 1);
    for (size_t i = 0; i < COUNT(shown); i++) {
        CHECK(json_get_int(json_get(nodes->items[i], "extras"), "variation") == shown[i]);
    }
    const Json *extras = json_get(json_get(file, "materials")->items[0], "extras");
    CHECK(json_get(extras, "variations")->count == 4 && json_get_int(extras, "frame_ticks") == 2 && !json_find(extras, "frames"));
}

/* The material of a wall with four pictures, for an arena that shows the third one of a texture with so many sets. */
static const Json *material_with_sets(size_t sets, const Pack **made)
{
    static const uint8_t head[] = {1, 2, 1, 1}, first[] = {0, 0}, third[] = {0x11, 0x11}, colours[] = {0xF8, 0x01, 0x07, 0xC1};
    static Pack pack;
    static Source source;
    Bytes other = {first, sizeof first};
    source = made_source();
    source.data = SET(SET({head, sizeof head}, SET(other, other, {third, sizeof third}, other), SET({colours, sizeof colours})));
    pack = pack_new("demo", &source, "demo", "1");
    LevelPictures pictures = {.pack = &pack, .bank = spans(source.data, 0), .sets = sets, .set = 2};
    Batch batch = made_batch();
    CHECK(level_picture_add(&pictures, &batch));
    PlacedObjects placed = {0};
    PUSH(&placed, (PlacedObject){.object = 7, .variation = RUNS_THROUGH, .batches = {&batch, 1, 1},
                                 .matrix = level_placement((Vec){0}, (Vec){{1, 1, 1}}, NO_TURN, 1)});
    Bytes blob;
    *made = &pack;
    return json_get(json_get(glb_parts(level_glb(&placed, &pictures), &blob), "materials")->items[0], "extras");
}

/* The bake of the light and the bounce of the renderer read the image of a material, so it must be the picture that shows. */
static void an_arena_holds_the_pictures_of_its_own_set_alone(void)
{
    static const char alone[] = "textures/demo/0000_02.png";
    const Pack *pack;
    const Json *extras = material_with_sets(4, &pack);
    CHECK(json_get(extras, "variations")->count == 1 && !strcmp(json_get_text(extras, "image"), alone) && pack->count == 1);
    Picture shown = png_read(pack_bytes(pack, alone));
    CHECK(shown.rgba[0] == 0 && shown.rgba[1] == 255 && shown.rgba[2] == 0);
    extras = material_with_sets(9, &pack);
    CHECK(json_get(extras, "variations")->count == 4 && !strcmp(json_get_text(extras, "image"), "textures/demo/0000_00.png"));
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
    Hold hold = {.grip = {{0, -0.3, 0.5}}, .foregrip = {{0.2, 0, 0.3}}, .bends = {{{-0.2, -1, -0.6}}, {{0.2, -1, -0.6}}}, .fingers = {{{0, 0, 1}}, {{-1, 0, 0.4}}},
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

static void an_authored_grip_that_folds_the_arm_is_refused(void)
{
    const Json *spec = json_read(bytes_text("{\"carried\": \"hand\", \"left\": \"barrel\", \"arms\": \"authored\", \"authored\": {"
                                            "\"grip\": [0.23, -0.51, 0.42], \"foregrip\": [0, 0.03, 0.56], "
                                            "\"bends\": [[-0.93, -0.4, 0], [0.3, -0.75, -0.6]], \"blade\": 25}}"),
                                 "hold");
    REFUSED("folds the arm", (void)hold_read(spec, nullptr, (Bytes){0}, nullptr));
}

/* A room of 20 metres with a red wall on each side, drawn from both sides, over a floor that is solid and not drawn. */
static void a_view_shows_the_walls_around_a_floor(void)
{
    static Corner corners[4][4];
    static Face faces[] = {{{0, 1, 2}}, {{0, 2, 3}}};
    static const double side[4][4] = {{0, 0, 20, 0}, {20, 0, 20, 20}, {20, 20, 0, 20}, {0, 20, 0, 0}}; /* x and z of both ends */
    Batch walls[4];
    for (int w = 0; w < 4; w++) {
        for (int k = 0; k < 4; k++) {
            int end = k == 1 || k == 2 ? 2 : 0;
            /* The walls reach under the floor, so the middle of a view that looks a little down meets one. */
            corners[w][k] = (Corner){.position = {{side[w][end], k < 2 ? -6 : 6, side[w][end + 1]}}};
        }
        walls[w] = (Batch){.skin = {.texture = NO_TEXTURE}, .colour = {200, 0, 0, 255}, .double_sided = true,
                           .corners = corners[w], .corner_count = 4, .faces = {faces, 2, 2}};
    }
    PlacedObject item = {.matrix = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}, .batches = {walls, 4, 4}};
    PlacedObjects placed = {&item, 1, 1};
    LevelPictures pictures = {0};
    Triangles floor = {0};
    PUSH(&floor, (Triangle){{{{0, 0, 0}}, {{0, 0, 20}}, {{20, 0, 0}}}, 0});
    PUSH(&floor, (Triangle){{{{20, 0, 0}}, {{0, 0, 20}}, {{20, 0, 20}}}, 0});
    Bytes view = level_view(&placed, &pictures, &floor);
    CHECK(same_bytes(view, level_view(&placed, &pictures, &floor)));
    Picture picture = png_read(view);
    CHECK(picture.width == VIEW_WIDTH && picture.height == VIEW_HEIGHT);
    const uint8_t *middle = picture.rgba + 4 * (VIEW_HEIGHT / 2 * VIEW_WIDTH + VIEW_WIDTH / 2);
    CHECK(middle[0] > 40 && !middle[1] && !middle[2] && middle[3] == 255);
    Triangles none = {0};
    REFUSED("no floor", (void)level_view(&placed, &pictures, &none));
    PlacedObjects empty = {0};
    REFUSED("shows nothing", (void)level_view(&empty, &pictures, &floor));
}

TestList level_tests(void)
{
    static const Test tests[] = {
        {"equal_corners_become_one_vertex", equal_corners_become_one_vertex},
        {"a_triangle_answers_its_height_only_where_it_reaches", a_triangle_answers_its_height_only_where_it_reaches},
        {"a_line_is_blocked_by_what_it_crosses", a_line_is_blocked_by_what_it_crosses},
        {"a_tile_gives_its_floors_and_ways", a_tile_gives_its_floors_and_ways},
        {"a_link_that_no_arena_has_is_refused", a_link_that_no_arena_has_is_refused},
        {"no_tracked_navmesh_holds_a_lift_link", no_tracked_navmesh_holds_a_lift_link},
        {"a_level_holds_no_moving_part", a_level_holds_no_moving_part},
        {"a_kill_box_covers_the_water_over_its_floor", a_kill_box_covers_the_water_over_its_floor},
        {"seeds_become_starts_on_the_floor", seeds_become_starts_on_the_floor},
        {"a_flag_and_its_bases_stand_on_the_floor", a_flag_and_its_bases_stand_on_the_floor},
        {"a_place_that_the_game_does_not_find_is_refused", a_place_that_the_game_does_not_find_is_refused},
        {"a_placed_object_turns_z_over", a_placed_object_turns_z_over},
        {"a_row_holds_its_mesh_in_a_box_of_any_size", a_row_holds_its_mesh_in_a_box_of_any_size},
        {"a_wall_names_its_picture_and_water_runs_through_all", a_wall_names_its_picture_and_water_runs_through_all},
        {"an_arena_holds_the_pictures_of_its_own_set_alone", an_arena_holds_the_pictures_of_its_own_set_alone},
        {"a_view_shows_the_walls_around_a_floor", a_view_shows_the_walls_around_a_floor},
        {"a_held_weapon_stays_on_the_line_of_fire", a_held_weapon_stays_on_the_line_of_fire},
        {"an_authored_grip_that_folds_the_arm_is_refused", an_authored_grip_that_folds_the_arm_is_refused},
    };
    return (TestList){tests, COUNT(tests)};
}
