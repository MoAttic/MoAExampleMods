/* The rays, the parts of the light and their shadows, on small levels built in code. The walkway has a floor in two pieces, a ramp that climbs
 * to a landing, a pillar and a lift. Every part is a piece of its own, as in a level, so no two of them share a chart. */
#include <math.h>

#include "core/collision.h"
#include "core/light_look.h"
#include "core/parallel.h"
#include "made.h"
#include "test.h"

static const Vec UP = {{0, 1, 0}}, DOWN = {{0, -1, 0}}, NONE = {0};
static const double FAR = 1e30;

Part made_sheet(double x0, double x1, double z0, double z1, double y0, double y1)
{
    return (Part){{{{x0, y0, z0}}, {{x0, y1, z1}}, {{x1, y1, z1}}, {{x1, y0, z0}}}, false};
}

void made_add(Scene *scene, Part part, int material)
{
    static const int order[2][2][3] = {{{0, 1, 2}, {0, 2, 3}}, {{0, 2, 1}, {0, 3, 2}}};
    Vec normal = vec_scaled(unit_vec(triangle_normal(part.corner)), part.turned ? -1 : 1);
    int piece = scene->faces.count ? scene->faces.items[scene->faces.count - 1].piece + 1 : 0;
    for (int f = 0; f < 2; f++) {
        SceneFace face = {.normal = {normal, normal, normal}, .material = material, .piece = piece};
        for (int k = 0; k < 3; k++) {
            int corner = order[part.turned][f][k];
            face.corner[k] = part.corner[corner];
            face.uv[k][0] = corner > 1;
            face.uv[k][1] = corner == 1 || corner == 2;
        }
        PUSH(&scene->faces, face);
    }
}

Scene made_scene(void)
{
    Scene out = {.materials = mem(2, sizeof *out.materials), .material_count = 1};
    out.materials[0] = scene_plain((double[]){0.5, 0.5, 0.5});
    return out;
}

LightProfile made_profile(double density, size_t rays, size_t bounces)
{
    return (LightProfile){.density = density, .rays = rays, .bounces = bounces, .reach = 3, .contact = 1, .ceiling = 0.9, .percentile = 5,
                          .match = 0.5, .least_ratio = 1, .most_ratio = 1000};
}

Lamp *made_lamp(LightProfile *profile, const char *name, Vec at)
{
    Lamp *out = &profile->lamps[profile->lamp_count++];
    *out = (Lamp){.name = name, .at = at, .colour = {{1, 1, 1}}, .intensity = 10, .radius = 0.2, .range = 40, .shadow = true};
    return out;
}

static void add_sun(LightProfile *profile, Vec direction, double angle)
{
    profile->suns[profile->sun_count++] = (Sun){.name = "sun", .colour = {{1, 1, 1}}, .direction = direction, .angle = angle};
}

/* A floor of 10 by 10 metres with a slab over its west part, 2 metres up. The slab ends at 4 metres and has two sides. */
static Scene room(void)
{
    Scene scene = made_scene();
    Part slab = made_sheet(0, 4, 0, 10, 2, 2);
    made_add(&scene, made_sheet(0, 10, 0, 10, 0, 0), 0);
    made_add(&scene, slab, 0);
    slab.turned = true;
    made_add(&scene, slab, 0);
    return scene;
}

/* The texel of a chart under a place. */
static size_t texel_at(const Lit *lit, size_t chart, Vec at)
{
    const Chart *c = &lit->charts.items[chart];
    int x = (int)((vec_dot(at, c->axes[0]) - c->low[0]) * c->scale[0] + 0.5), y = (int)((vec_dot(at, c->axes[1]) - c->low[1]) * c->scale[1] + 0.5);
    return chart_texel(c, x, y);
}

/* A part of the light on the floor of the room, under the slab and beside it. */
static void floor_light(const Lit *lit, const Layers *layers, LightPart part, double out[static 2])
{
    out[0] = layers->parts[part][3 * texel_at(lit, 0, (Vec){{2, 0, 5}})];
    out[1] = layers->parts[part][3 * texel_at(lit, 0, (Vec){{7.5, 0, 5}})];
}

static double sum_of(const Layers *layers, LightPart part)
{
    double out = 0;
    for (size_t i = 0; i < (size_t)3 * LIGHT_WIDTH * layers->height; i++) {
        out += layers->parts[part][i];
    }
    return out;
}

/* What the walls let through of the only light at a place, or -1 when it does not reach the place. */
static double open_at(const Lit *lit, Vec place, Vec normal)
{
    Reaches reached = {0};
    (void)lit_direct(lit, place, normal, normal, NONE, &reached);
    return reached.count ? reached.items[0].open : -1;
}

/* --- the scene and the rays --- */

static const char BASE[] = "levels/demo/walk";
enum { WEST, EAST, SLOPE, LANDING, PILLAR, LIFT, WALKWAY };

static void walkway(Part out[static WALKWAY], bool turned)
{
    out[WEST] = made_sheet(0, 10, 0, 20, 0, 0);
    out[EAST] = made_sheet(10, 20, 0, 20, 0, 0);
    out[SLOPE] = made_sheet(8, 11, 6, 14, 4, 0);
    out[LANDING] = made_sheet(8, 11, 2, 6, 4, 4);
    out[PILLAR] = (Part){{{{15, 0, 9}}, {{15, 0, 10}}, {{15, 6, 10}}, {{15, 6, 9}}}, false};
    out[LIFT] = made_sheet(2, 5, 14, 17, 3, 3);
    for (size_t i = SLOPE; i <= PILLAR; i++) {
        out[i].turned = turned;
    }
}

/* The walkway without its lift. */
static Scene still_walkway(bool turned)
{
    Scene scene = made_scene();
    Part parts[WALKWAY];
    walkway(parts, turned);
    for (size_t i = 0; i < LIFT; i++) {
        made_add(&scene, parts[i], 0);
    }
    return scene;
}

/* The walkway as a file. Its still parts have names, as an importer may give them, and only the lift moves. */
static Bytes walkway_file(bool turned)
{
    static const char *const names[WALKWAY] = {nullptr, "floor-east", "ramp", "landing", "pillar", "lift1"};
    static const double same[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Part parts[WALKWAY];
    walkway(parts, turned);
    Glb glb = glb_new();
    Json *meshes = json_list(), *nodes = json_list(), *materials = json_list();
    for (size_t p = 0; p < WALKWAY; p++) {
        Scene one = made_scene();
        Doubles positions = {0}, normals = {0}, uvs = {0}, corners = {0};
        made_add(&one, parts[p], 0);
        for (size_t i = 0; i < 6; i++) {
            const SceneFace *face = &one.faces.items[i / 3];
            for (size_t k = 0; k < 3; k++) {
                PUSH(&positions, face->corner[i % 3].v[k]);
                PUSH(&normals, face->normal[i % 3].v[k]);
            }
            PUSH(&uvs, 0);
            PUSH(&uvs, 0);
            PUSH(&corners, (double)i);
        }
        Json *attributes = JSON_NEW({"POSITION", glb_add(&glb, &positions, "VEC3", FORM_F32, GL_VERTICES)},
                                    {"NORMAL", glb_add(&glb, &normals, "VEC3", FORM_F32, GL_VERTICES)},
                                    {"TEXCOORD_0", glb_add(&glb, &uvs, "VEC2", FORM_F32, GL_VERTICES)});
        Json *primitives = json_list();
        json_push(primitives, JSON_NEW({"attributes", attributes}, {"material", json_int(0)},
                                       {"indices", glb_add(&glb, &corners, "SCALAR", FORM_U32, GL_INDICES)}));
        json_push(meshes, JSON_NEW({"primitives", primitives}));
        Json *node = JSON_NEW({"mesh", json_int((int64_t)p)}, {"matrix", json_floats(same, 16)});
        if (names[p]) {
            json_set(node, "name", json_text(names[p]));
        }
        json_push(nodes, node);
    }
    Json *surface = JSON_NEW({"baseColorFactor", json_floats((double[]){0.5, 0.5, 0.5, 1}, 4)}, {"metallicFactor", json_int(0)},
                             {"roughnessFactor", json_int(1)});
    json_push(materials, JSON_NEW({"name", json_text("grey")}, {"pbrMetallicRoughness", surface}));
    return glb_finish(&glb, JSON_NEW({"meshes", meshes}, {"nodes", nodes}, {"materials", materials}));
}

static Json *lifts_of(const char *node)
{
    Json *lifts = json_list();
    json_push(lifts, JSON_NEW({"node", json_text(node)}));
    return JSON_NEW({"lifts", lifts});
}

static Pack pack_of(const Source *source, bool turned)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    pack_add_from(&pack, text("%s/level.glb", BASE), walkway_file(turned), JSON_NEW({"overlay", json_text("made")}));
    return pack;
}

static void only_a_lift_of_the_level_moves(void)
{
    Source source = made_source();
    Pack pack = pack_of(&source, false);
    const char *geometry = text("%s/level.glb", BASE);
    Scene scene = scene_read(&pack, geometry, lifts_of("lift1"));
    CHECK(scene.faces.count == (size_t)2 * WALKWAY);
    for (size_t i = 0; i < scene.faces.count; i++) {
        CHECK(scene.faces.items[i].piece == (int)i / 2 && scene.faces.items[i].moving == (i / 2 == LIFT));
    }
    scene = scene_read(&pack, geometry, JSON_NEW({"name", json_text("walk")}));
    for (size_t i = 0; i < scene.faces.count; i++) {
        CHECK(!scene.faces.items[i].moving);
    }
    REFUSED("names 1 lifts and draws 0", (void)scene_read(&pack, geometry, lifts_of("lift2")));
}

static bool blocked(const Tracer *tracer, Vec from, Vec to) { return tracer_blocked(tracer, from, vec_minus(to, from), 1); }

/* A cartridge draws only the side that a player sees, so a part may look either way. */
static void every_still_part_holds_light_off_from_both_sides(void)
{
    Source source = made_source();
    for (int turned = 0; turned < 2; turned++) {
        Pack pack = pack_of(&source, turned);
        Scene scene = scene_read(&pack, text("%s/level.glb", BASE), lifts_of("lift1"));
        const Tracer *tracer = tracer_open(&scene);
        for (int i = 0; i < 230; i++) {
            Vec under = {{9.5, 0.01, 2.2 + 0.05 * i}}, over = {{9.5, 9, 2.2 + 0.05 * i}}; /* the landing, the crease and the ramp */
            CHECK(blocked(tracer, under, over) && blocked(tracer, over, under));
        }
        CHECK(blocked(tracer, (Vec){{14, 3, 9.5}}, (Vec){{16, 3, 9.5}}) && blocked(tracer, (Vec){{16, 3, 9.5}}, (Vec){{14, 3, 9.5}}));
        CHECK(!blocked(tracer, (Vec){{3.5, 0.01, 15.5}}, (Vec){{3.5, 9, 15.5}})); /* the bake does not know where the lift stands */
    }
}

static double chance(uint32_t *state)
{
    *state = *state * 1664525 + 1013904223;
    return (*state >> 8U) / 16777216.0;
}

static Vec chance_vec(uint32_t *state, double wide)
{
    double x = chance(state), y = chance(state), z = chance(state);
    return (Vec){{wide * (x - 0.5), wide * (y - 0.5), wide * (z - 0.5)}};
}

/* The nearest triangle that a ray meets, found without a tree. */
static bool plain_hit(const Scene *scene, Vec origin, Vec way, double reach, Hit *hit)
{
    bool found = false;
    hit->distance = reach;
    for (size_t i = 0; i < scene->faces.count; i++) {
        const Vec *c = scene->faces.items[i].corner;
        Vec first = vec_minus(c[1], c[0]), second = vec_minus(c[2], c[0]), p = vec_cross(way, second), s = vec_minus(origin, c[0]);
        Vec q = vec_cross(s, first);
        double size = vec_dot(first, p), u = vec_dot(s, p) / size, v = vec_dot(way, q) / size, t = vec_dot(second, q) / size;
        if (fabs(size) >= 1e-12 && u >= 0 && u <= 1 && v >= 0 && u + v <= 1 && t > 0 && t < hit->distance) {
            *hit = (Hit){t, u, v, i};
            found = true;
        }
    }
    return found;
}

static void the_tree_meets_what_a_plain_search_meets(void)
{
    uint32_t state = 7;
    for (size_t size = 0; size < 900; size = 3 * size + 1) {
        Scene scene = made_scene();
        for (size_t i = 0; i < size; i++) {
            Vec at = chance_vec(&state, 100);
            SceneFace face = {.corner = {at, vec_add(at, chance_vec(&state, 60)), vec_add(at, chance_vec(&state, 60))}};
            if (i % 5 == 0) { /* walls along the axes make flat boxes */
                face.corner[1].v[i % 3] = face.corner[2].v[i % 3] = at.v[i % 3];
            }
            PUSH(&scene.faces, face);
        }
        const Tracer *tracer = tracer_open(&scene);
        size_t hits = 0;
        for (int i = 0; i < 1500; i++) {
            Vec from = chance_vec(&state, 130), way = chance_vec(&state, 2);
            if (i % 4 == 0) {
                way = (Vec){0};
                way.v[i / 4 % 3] = i % 8 ? 1 : -1;
            }
            double reach = i % 3 ? FAR : 20;
            Hit wanted, hit;
            bool meets = plain_hit(&scene, from, way, reach, &wanted), found = tracer_hit(tracer, from, way, reach, &hit);
            CHECK(meets == found && meets == tracer_blocked(tracer, from, way, reach));
            CHECK(!meets || (hit.face == wanted.face && hit.distance == wanted.distance && hit.u == wanted.u && hit.v == wanted.v));
            hits += meets;
        }
        CHECK(size < 100 || hits > 100);
    }
}

static void of_two_triangles_in_one_place_the_first_is_hit(void)
{
    Scene scene = made_scene();
    for (int i = 0; i < 9; i++) {
        made_add(&scene, made_sheet(0, 1, 0, 1, 0, 0), 0);
    }
    Hit hit;
    CHECK(tracer_hit(tracer_open(&scene), (Vec){{0.9, 1, 0.1}}, DOWN, FAR, &hit) && hit.face < 2);
}

static void a_hole_of_a_picture_lets_a_ray_pass(void)
{
    /* the left half of the picture is solid, and the second copy of it is mirrored */
    static const uint8_t pixels[] = {255, 0, 0, 255, 0, 0, 0, 0};
    Scene scene = made_scene();
    scene.materials[1] = scene_painted("fence", (Picture){2, 1, pixels}, true);
    scene.material_count = 2;
    CHECK(scene.materials[1].cutout && scene.materials[1].albedo.v[0] == 1 && scene.materials[1].albedo.v[1] == 0);
    made_add(&scene, made_sheet(0, 4, 0, 4, 0, 0), 1);
    for (size_t i = 0; i < 6; i++) {
        scene.faces.items[i / 3].uv[i % 3][0] *= 2;
    }
    const Tracer *tracer = tracer_open(&scene);
    static const bool solid[4] = {true, false, false, true};
    for (int i = 0; i < 4; i++) {
        CHECK(tracer_blocked(tracer, (Vec){{0.5 + i, 1, 1.3}}, DOWN, FAR) == solid[i]);
    }
}

static void a_material_of_a_file_is_white_by_default_and_never_loses_a_hole(void)
{
    static const uint8_t holes[] = {255, 0, 0, 255, 0, 0, 0, 0};
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Json *row = JSON_NEW({"overlay", json_text("made")}), *plain = JSON_NEW({"metallicFactor", json_int(0)});
    pack_add_from(&pack, "textures/demo/fence.png", png_write(2, 1, holes), row);
    static const char *const modes[] = {"MASK", "BLEND", "OPAQUE"};
    for (size_t i = 0; i < COUNT(modes); i++) {
        Json *materials = json_list();
        json_push(materials, JSON_NEW({"name", json_text("plain")}, {"pbrMetallicRoughness", plain}));
        json_push(materials, JSON_NEW({"name", json_text("fence")}, {"pbrMetallicRoughness", plain}, {"alphaMode", json_text(modes[i])},
                                      {"extras", JSON_NEW({"image", json_text("textures/demo/fence.png")})}));
        Glb glb = glb_new();
        const char *path = text("levels/demo/%zu/level.glb", i);
        pack_add_from(&pack, path, glb_finish(&glb, JSON_NEW({"meshes", json_list()}, {"nodes", json_list()}, {"materials", materials})), row);
        if (i < 2) {
            Scene scene = scene_read(&pack, path, JSON_NEW({"name", json_text("made")}));
            CHECK(scene.materials[0].albedo.v[1] == 1 && scene.materials[1].cutout);
        } else {
            REFUSED("has holes and is drawn solid", (void)scene_read(&pack, path, JSON_NEW({"name", json_text("made")})));
        }
    }
}

/* --- threads --- */

static void count_number(void *context, size_t number)
{
    int *counts = context;
    counts[number]++;
    memset(mem(100, 1), 1, 100);
}

static void refuse_number(void *context, size_t number)
{
    (void)context;
    NEED(number != 300, "number %zu is refused", number);
}

static void every_number_is_worked_on_once_and_a_refusal_comes_back(void)
{
    int counts[1000] = {0};
    parallel(COUNT(counts), count_number, counts);
    for (size_t i = 0; i < COUNT(counts); i++) {
        CHECK(counts[i] == 1);
    }
    parallel(0, refuse_number, nullptr);
    REFUSED("number 300 is refused", parallel(1000, refuse_number, nullptr));
}

/* --- suns and lamps at one place --- */

static void no_light_from_behind_a_wall_reaches_its_rim(void)
{
    /* The rounded normal of a rim leans over it, and a ray that starts there passes the edge of the wall itself. */
    Scene scene = room();
    Vec place = {{9.98, 0.05, 5}}, leaning = {{0.8, 0.6, 0}};
    for (int lamp = 0; lamp < 2; lamp++) {
        LightProfile profile = made_profile(1, 1, 0);
        if (lamp) {
            made_lamp(&profile, "below", (Vec){{12, -0.5, 5}});
        } else {
            add_sun(&profile, (Vec){{-0.96, 0.28, 0}}, 0);
        }
        Lit lit = lit_open(&scene, &profile);
        Reaches reached = {0};
        (void)lit_direct(&lit, place, leaning, leaning, NONE, &reached);
        (void)lit_direct(&lit, place, leaning, UP, NONE, &reached);
        CHECK(reached.count == 2 && reached.items[0].open == 1 && reached.items[1].open == 0);
    }
}

static void a_rounded_normal_that_looks_away_throws_no_shadow(void)
{
    /* At the corner of a pillar the normal of a point may be that of the next side. The lamp still sees the wall. */
    Scene scene = room();
    LightProfile profile = made_profile(1, 1, 0);
    add_sun(&profile, (Vec){{-0.6, -0.8, 0}}, 0);
    made_lamp(&profile, "near", (Vec){{9.5, 1.5, 5}});
    made_lamp(&profile, "under", (Vec){{9.5, -1.5, 5}});
    Lit lit = lit_open(&scene, &profile);
    Reaches reached = {0};
    Direct light = lit_direct(&lit, (Vec){{8, 0.05, 5}}, (Vec){{-1, 0, 0}}, UP, NONE, &reached);
    CHECK(reached.count == 2 && reached.items[0].light == 0 && reached.items[1].light == 1);
    CHECK(reached.items[0].share == 0 && reached.items[0].open == 1 && reached.items[1].share == 0 && reached.items[1].open == 1);
    CHECK(light.suns.v[0] == 0 && light.lamps.v[0] == 0);
}

static void a_lamp_fades_to_its_range_and_a_spot_to_its_cone(void)
{
    Scene scene = room();
    LightProfile profile = made_profile(1, 1, 0);
    Lamp *lamp = made_lamp(&profile, "lamp", (Vec){{7, 4, 5}});
    lamp->range = 5;
    Lit lit = lit_open(&scene, &profile);
    Reaches reached = {0};
    double under = lit_direct(&lit, (Vec){{7, 0.01, 5}}, UP, UP, NONE, &reached).lamps.v[0];
    CHECK(under > 0.1 && open_at(&lit, (Vec){{7, 0.01, 8.5}}, UP) == -1);
    lamp->spot = true;
    lamp->direction = DOWN;
    lamp->inner = 0.95;
    lamp->outer = 0.9;
    CHECK(lit_direct(&lit, (Vec){{7, 0.01, 5}}, UP, UP, NONE, &reached).lamps.v[0] == under);
    CHECK(open_at(&lit, (Vec){{7, 0.01, 7.5}}, UP) == -1);
    lamp->direction = UP;
    CHECK(open_at(&lit, (Vec){{7, 0.01, 5}}, UP) == -1);
}

/* --- the shade of soft lamps --- */

static Lamp *fill_lamp(LightProfile *profile, double x, double y, double z)
{
    Lamp *lamp = made_lamp(profile, "fill", (Vec){{x, y, z}});
    lamp->radius = 5;
    lamp->range = 30;
    lamp->shadow = false;
    return lamp;
}

/* The largest step between two places beside each other. */
static double largest_step(const Lit *lit, Vec from, Vec step, int count)
{
    double out = 0, before = open_at(lit, from, UP);
    for (int i = 1; i < count; i++) {
        double open = open_at(lit, vec_add(from, vec_scaled(step, i)), UP);
        out = fmax(out, fabs(open - before));
        before = open;
    }
    return out;
}

static void the_shade_under_a_ramp_runs_on_to_its_landing(void)
{
    static const double heights[] = {1, 2, 3, 6}; /* the ramp climbs past the lamp, or never does */
    for (int turned = 0; turned < 2; turned++) {
        Scene scene = still_walkway(turned);
        for (size_t i = 0; i < COUNT(heights); i++) {
            LightProfile profile = made_profile(1, 1, 0);
            fill_lamp(&profile, 4, heights[i], 10);
            Lit lit = lit_open(&scene, &profile);
            CHECK(largest_step(&lit, (Vec){{9.5, 0.01, 13}}, (Vec){{0, 0, -0.05}}, 220) < 0.12);
        }
    }
    Scene scene = still_walkway(false);
    LightProfile profile = made_profile(1, 1, 0);
    fill_lamp(&profile, 9.5, 9, 8);
    Lit lit = lit_open(&scene, &profile);
    CHECK(open_at(&lit, (Vec){{9.5, 0.01, 7}}, UP) < 0.6 && open_at(&lit, (Vec){{9.5, 0.01, 5}}, UP) < 0.6);
    CHECK(open_at(&lit, (Vec){{2, 0.01, 7}}, UP) > 0.9);
}

static void the_side_of_a_ramp_throws_a_soft_edge_on_the_floor(void)
{
    static const double heights[] = {2, 6}, rows[] = {4, 7, 9};
    for (int turned = 0; turned < 2; turned++) {
        Scene scene = still_walkway(turned);
        for (size_t i = 0; i < COUNT(heights) * COUNT(rows); i++) {
            LightProfile profile = made_profile(1, 1, 0);
            fill_lamp(&profile, 4, heights[i / COUNT(rows)], 10);
            Lit lit = lit_open(&scene, &profile);
            CHECK(largest_step(&lit, (Vec){{6, 0.01, rows[i % COUNT(rows)]}}, (Vec){{0.05, 0, 0}}, 160) < 0.12);
        }
    }
}

static void walls_take_the_shade_of_a_near_part_as_floors_do(void)
{
    for (int turned = 0; turned < 2; turned++) {
        Scene scene = still_walkway(turned);
        LightProfile profile = made_profile(1, 1, 0);
        made_lamp(&profile, "fill", (Vec){{20, 3, 9.5}})->shadow = false;
        Lit lit = lit_open(&scene, &profile);
        Vec east = {{1, 0, 0}};
        CHECK(fabs(open_at(&lit, (Vec){{13, 2, 9.5}}, east) - 0.35) < 1e-6);
        CHECK(open_at(&lit, (Vec){{13, 2, 16}}, east) == 1);
    }
}

static void a_hard_shadow_crosses_from_ramp_to_landing_without_a_gap(void)
{
    for (int turned = 0; turned < 2; turned++) {
        Scene scene = still_walkway(turned);
        LightProfile profile = made_profile(1, 1, 0);
        made_lamp(&profile, "lamp", (Vec){{9.5, 12, 6}})->radius = 0.01;
        Lit lit = lit_open(&scene, &profile);
        for (int i = 0; i < 180; i++) {
            CHECK(open_at(&lit, (Vec){{9.5, 0.01, 3 + 0.05 * i}}, UP) == 0);
        }
    }
}

static void two_pieces_of_a_floor_meet_in_the_same_light(void)
{
    for (int i = 0; i < 3; i++) {
        Scene scene = still_walkway(false);
        LightProfile profile = made_profile(4, 1, 0);
        if (i < 2) {
            fill_lamp(&profile, 4, i ? 7 : 2, 10);
        } else {
            made_lamp(&profile, "lamp", (Vec){{4, 7, 9}});
        }
        Lit lit = lit_open(&scene, &profile);
        Layers layers = layers_bake(&lit);
        const double *light = layers.parts[PART_LAMPS];
        double seam = 0, inside = 0, texel = 10 / 41.0;
        for (int row = 0; row < 82; row++) {
            double z = 20 * row / 81.0;
            double west = light[3 * texel_at(&lit, WEST, (Vec){{10, 0, z}})], east = light[3 * texel_at(&lit, EAST, (Vec){{10, 0, z}})];
            seam += fabs(west - east);
            inside += (fabs(west - light[3 * texel_at(&lit, WEST, (Vec){{10 - texel, 0, z}})]) +
                       fabs(east - light[3 * texel_at(&lit, EAST, (Vec){{10 + texel, 0, z}})])) / 2;
        }
        CHECK(inside > 0 && seam < 0.5 * inside);
    }
}

/* A floor of 20 by 20 metres and a deck of one side, 3 metres over it. */
static Scene deck(double low, double high, bool turned)
{
    Scene scene = made_scene();
    Part part = made_sheet(low, high, low, high, 3, 3);
    part.turned = turned;
    made_add(&scene, made_sheet(0, 20, 0, 20, 0, 0), 0);
    made_add(&scene, part, 0);
    return scene;
}

static void a_deck_shades_its_floor_from_every_lamp_over_it(void)
{
    static const Vec under = {{10, 0.001, 10}}, beside = {{16, 0.001, 10}};
    for (int turned = 0; turned < 2; turned++) {
        Scene scene = deck(8, 12, turned), ceiling = deck(0, 20, turned);
        LightProfile hard = made_profile(1, 1, 0), soft = hard, low = hard;
        made_lamp(&hard, "hard", (Vec){{10, 8, 10}});
        made_lamp(&soft, "soft", (Vec){{13, 8, 10}})->shadow = false;
        made_lamp(&low, "low", (Vec){{13, 2, 10}})->shadow = false;
        Lit lit = lit_open(&scene, &hard);
        CHECK(open_at(&lit, under, UP) == 0 && open_at(&lit, beside, UP) == 1);
        lit.profile = &soft;
        CHECK(open_at(&lit, under, UP) > 0 && open_at(&lit, under, UP) < 0.5 * open_at(&lit, beside, UP));
        lit.profile = &low; /* it hangs under the deck */
        CHECK(open_at(&lit, under, UP) == open_at(&lit, beside, UP));
        lit = lit_open(&ceiling, &soft); /* a ceiling shades its whole floor alike */
        CHECK(fabs(open_at(&lit, under, UP) - open_at(&lit, beside, UP)) < 1e-6);
    }
}

static void a_floor_is_covered_by_a_deck_and_not_by_a_ceiling(void)
{
    for (int turned = 0; turned < 2; turned++) {
        LightProfile profile = made_profile(1, 1, 0);
        Scene scene = deck(8, 12, turned), ceiling = deck(-20, 40, turned);
        Lit lit = lit_open(&scene, &profile);
        double edge = lit_cover(&lit, (Vec){{12, 0.03, 10}});
        CHECK(fabs(lit_cover(&lit, (Vec){{10, 0.03, 10}}) - 1) < 1e-9 && edge > 0 && edge < 1);
        CHECK(lit_cover(&lit, (Vec){{16, 0.03, 10}}) == 0);
        lit = lit_open(&ceiling, &profile);
        CHECK(lit_cover(&lit, (Vec){{10, 0.03, 10}}) == 0);
    }
}

/* --- the parts of a bake --- */

static void a_roof_blocks_a_sun_and_a_low_sun_gives_less(void)
{
    Scene scene = room();
    LightProfile profile = made_profile(1, 16, 1);
    add_sun(&profile, DOWN, 0);
    double light[2];
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    floor_light(&lit, &layers, PART_SUNS, light);
    CHECK(light[0] == 0 && fabs(light[1] - 1) < 1e-9 && sum_of(&layers, PART_LAMPS) == 0 && sum_of(&layers, PART_SKY) == 0);
    profile.suns[0].direction = (Vec){{0, -0.6, 0.8}};
    layers = layers_bake(&lit);
    floor_light(&lit, &layers, PART_SUNS, light);
    CHECK(fabs(light[1] - 0.6) < 1e-9);
}

static void the_edge_of_a_shadow_is_blended_and_the_rest_stays(void)
{
    /* The slab ends at 4 metres, and a sun that leans throws its edge across the texels of the floor. */
    Scene scene = room();
    LightProfile profile = made_profile(1, 1, 0);
    add_sun(&profile, (Vec){{0.31, -0.93, 0.196}}, 0);
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    const Chart *chart = &lit.charts.items[0];
    size_t whole_ones = 0, dark = 0, blended = 0;
    for (int i = 0; i < chart->size[0] * chart->size[1]; i++) {
        size_t texel = chart_texel(chart, i % chart->size[0], i / chart->size[0]);
        double open = (double)layers.named[0].open[texel];
        CHECK(open * 4 == floor(open * 4) && fabs(layers.parts[PART_SUNS][3 * texel] - 0.93 * open) < 1e-6);
        whole_ones += open == 1;
        dark += open == 0;
        blended += open > 0 && open < 1;
    }
    CHECK(whole_ones && dark && blended);
}

static void a_sheet_is_lit_from_the_side_of_the_level(void)
{
    /* Lava is one sheet, and its triangles look up or down. A player stands over it and sees both alike. */
    for (int turned = 0; turned < 2; turned++) {
        Scene scene = made_scene();
        Part sheet = made_sheet(0, 10, 0, 10, 0, 0), ceiling = made_sheet(0, 10, 0, 10, 4, 4);
        sheet.turned = turned;
        ceiling.turned = true;
        made_add(&scene, sheet, 0);
        made_add(&scene, ceiling, 0);
        LightProfile profile = made_profile(1, 1, 0);
        made_lamp(&profile, "lamp", (Vec){{5, 2, 5}});
        Lit lit = lit_open(&scene, &profile);
        Layers layers = layers_bake(&lit);
        for (int i = 0; i <= 10; i++) {
            CHECK(layers.parts[PART_LAMPS][3 * texel_at(&lit, 0, (Vec){{i, 0, 3}})] > 0);
        }
    }
}

static void a_floor_with_a_step_on_its_middle_is_lit_from_above(void)
{
    /* The middle of the floor lies under the step, whose faces look out, and over a room. It is no sheet that looks the wrong way. */
    Scene scene = made_scene();
    made_add(&scene, made_sheet(0, 10, 0, 10, 0, 0), 0);
    made_add(&scene, made_sheet(3, 7, 3, 7, 0.2, 0.2), 0);
    made_add(&scene, made_sheet(-5, 15, -5, 15, -4, -4), 0);
    Part wall = {{{{-5, -4, -5}}, {{15, -4, -5}}, {{15, 8, -5}}, {{-5, 8, -5}}}, false};
    made_add(&scene, wall, 0);
    LightProfile profile = made_profile(2, 1, 0);
    made_lamp(&profile, "above", (Vec){{5, 5, 5}});
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    for (int i = 0; i <= 10; i++) {
        CHECK(layers.parts[PART_LAMPS][3 * texel_at(&lit, 0, (Vec){{i, 0, 1}})] > 0);
    }
    CHECK(layers.parts[PART_LAMPS][3 * texel_at(&lit, 0, (Vec){{5, 0, 5}})] == 0); /* the step holds the light off */
}

static void a_face_shrunk_to_one_point_draws_nothing_and_stops_no_bake(void)
{
    /* A story level holds models scaled so small that all corners of a face fall on one point. */
    Scene scene = made_scene();
    made_add(&scene, made_sheet(0, 10, 0, 10, 0, 0), 0);
    Part point = {{{{2, 1, 2}}, {{2, 1, 2}}, {{2, 1, 2}}, {{2, 1, 2}}}, false};
    made_add(&scene, point, 0);
    LightProfile profile = made_profile(1, 1, 0);
    made_lamp(&profile, "lamp", (Vec){{5, 2, 5}});
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    for (int i = 0; i <= 10; i++) {
        CHECK(layers.parts[PART_LAMPS][3 * texel_at(&lit, 0, (Vec){{i, 0, 3}})] > 0);
    }
}

static void a_deck_under_the_open_sky_is_lit_from_above(void)
{
    Scene scene = made_scene();
    Part under = made_sheet(5, 15, 5, 15, 3, 3);
    made_add(&scene, made_sheet(0, 20, 0, 20, 0, 0), 0);
    made_add(&scene, under, 0);
    under.turned = true;
    made_add(&scene, under, 0);
    LightProfile profile = made_profile(1, 1, 0);
    add_sun(&profile, DOWN, 0);
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    for (int i = 6; i < 15; i++) {
        Vec at = {{i, 3, 10}};
        CHECK(fabs(layers.parts[PART_SUNS][3 * texel_at(&lit, 1, at)] - 1) < 1e-9 && layers.parts[PART_SUNS][3 * texel_at(&lit, 2, at)] == 0);
    }
}

/* A floor with a pillar on it from 4 to 6 metres, open at its foot as in a cartridge level. */
static Scene pillar(void)
{
    static const double a = 4, b = 6, h = 3;
    Scene scene = made_scene();
    made_add(&scene, made_sheet(0, 10, 0, 10, 0, 0), 0);
    made_add(&scene, made_sheet(a, b, a, b, h, h), 0);
    made_add(&scene, (Part){{{{a, 0, b}}, {{b, 0, b}}, {{b, h, b}}, {{a, h, b}}}, false}, 0);
    made_add(&scene, (Part){{{{b, 0, a}}, {{a, 0, a}}, {{a, h, a}}, {{b, h, a}}}, false}, 0);
    made_add(&scene, (Part){{{{b, 0, b}}, {{b, 0, a}}, {{b, h, a}}, {{b, h, b}}}, false}, 0);
    made_add(&scene, (Part){{{{a, 0, a}}, {{a, 0, b}}, {{a, h, b}}, {{a, h, a}}}, false}, 0);
    return scene;
}

static void the_floor_under_a_pillar_takes_the_light_beside_it(void)
{
    Scene scene = pillar();
    LightProfile profile = made_profile(1, 16, 1);
    add_sun(&profile, DOWN, 0);
    profile.sky = (Vec){{1, 1, 1}};
    Lit lit = lit_open(&scene, &profile);
    CHECK(lit_inside(&lit, (Vec){{5, 0.01, 5}}) && !lit_inside(&lit, (Vec){{3.9, 0.01, 5}}));
    CHECK(!lit_inside(&lit, (Vec){{5, 3.01, 5}}) && !lit_inside(&lit, (Vec){{6.01, 1, 5}}));
    Layers layers = layers_bake(&lit);
    const Chart *chart = &lit.charts.items[0];
    for (int i = 0; i < chart->size[0] * chart->size[1]; i++) {
        size_t texel = chart_texel(chart, i % chart->size[0], i / chart->size[0]);
        CHECK(fabs(layers.parts[PART_SUNS][3 * texel] - 1) < 1e-9 && fabs((double)layers.named[0].open[texel] - 1) < 1e-6);
        CHECK(layers.parts[PART_SKY][3 * texel] > 0.4);
    }
}

static void near_surfaces_hold_the_sky_off_unless_contact_is_zero(void)
{
    Scene scene = room();
    LightProfile profile = made_profile(1, 16, 0);
    profile.sky = (Vec){{0.1, 0.1, 0.1}};
    profile.reach = 30;
    double light[2];
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    floor_light(&lit, &layers, PART_SKY, light);
    CHECK(light[0] < 0.8 * light[1]);
    profile.contact = 0;
    profile.ground = (Vec){{0.3, 0.3, 0.3}};
    layers = layers_bake(&lit);
    /* A surface that faces up gets the sky alone, and one that faces down the ground alone. */
    for (size_t i = 0; i < (size_t)3 * LIGHT_WIDTH * layers.height; i++) {
        double sky = layers.parts[PART_SKY][i], ground = layers.parts[PART_BOUNCE][i];
        CHECK((sky == 0 || fabs(sky - 0.1) < 1e-9) && (ground == 0 || fabs(ground - 0.3) < 1e-9) && (sky == 0 || ground == 0));
    }
}

static void light_comes_back_once_for_each_round(void)
{
    Scene scene = room();
    double sums[3];
    for (size_t n = 0; n < 3; n++) {
        LightProfile profile = made_profile(1, 16, n);
        add_sun(&profile, DOWN, 0);
        Lit lit = lit_open(&scene, &profile);
        Layers layers = layers_bake(&lit);
        sums[n] = sum_of(&layers, PART_BOUNCE);
    }
    CHECK(sums[0] == 0 && sums[1] > 0 && sums[2] >= sums[1] && sums[2] < 2 * sums[1]);
}

static void a_glowing_texture_shines_and_lights_its_surroundings(void)
{
    static const uint8_t red[] = {255, 0, 0, 255};
    Scene scene = room();
    scene.materials[1] = scene_painted("textures/a/lava.png", (Picture){1, 1, red}, false);
    scene.material_count = 2;
    made_add(&scene, (Part){{{{0, 0, 0}}, {{10, 0, 0}}, {{10, 4, 0}}, {{0, 4, 0}}}, false}, 1);
    LightProfile profile = made_profile(1, 16, 1);
    profile.glows[profile.glow_count++] = (Glow){"textures/a/lava.png", {{3, 1, 0}}};
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    double light[2];
    floor_light(&lit, &layers, PART_BOUNCE, light);
    CHECK(layers.parts[PART_LAMPS][3 * texel_at(&lit, 3, (Vec){{5, 2, 0}})] == 3 && light[1] > 0);
    profile.glows[0].texture = "textures/a/ice.png";
    REFUSED("draws no textures/a/ice.png", (void)lit_open(&scene, &profile));
}

static void any_number_of_threads_gives_the_same_light(void)
{
    Scene scene = still_walkway(false);
    LightProfile profile = made_profile(2, 16, 2);
    add_sun(&profile, (Vec){{0.6, -0.8, 0}}, 1);
    made_lamp(&profile, "live", (Vec){{4, 5, 9}})->live = true;
    fill_lamp(&profile, 12, 3, 12);
    profile.sky = (Vec){{0.1, 0.1, 0.2}};
    Lit lit = lit_open(&scene, &profile);
    parallel_limit(1);
    Layers one = layers_bake(&lit);
    parallel_limit(7);
    Layers many = layers_bake(&lit);
    parallel_limit(0);
    size_t texels = LIGHT_WIDTH * one.height;
    CHECK(one.height == many.height && one.named_count == 2 && many.named_count == 2);
    for (size_t p = 0; p < PARTS; p++) {
        CHECK(!memcmp(one.parts[p], many.parts[p], 3 * texels * sizeof(double)));
    }
    for (size_t i = 0; i < 2; i++) {
        CHECK(!memcmp(one.named[i].open, many.named[i].open, texels * sizeof(float)) && one.named[i].meets == many.named[i].meets);
    }
}

/* --- channels and exposure --- */

static void a_live_lamp_leaves_the_lamps_and_keeps_its_visibility(void)
{
    Scene scene = room();
    LightProfile profile = made_profile(1, 16, 1);
    Lamp *lamp = made_lamp(&profile, "lamp", (Vec){{5, 4, 5}});
    Lit lit = lit_open(&scene, &profile);
    Layers still = layers_bake(&lit);
    lamp->live = true;
    Layers live = layers_bake(&lit);
    size_t numbers = (size_t)3 * LIGHT_WIDTH * live.height;
    CHECK(!still.named_count && live.named_count == 1 && sum_of(&live, PART_LAMPS) == 0);
    CHECK(!memcmp(still.parts[PART_LAMPS], live.parts[PART_LIVE], numbers * sizeof(double)));
    CHECK(!memcmp(still.parts[PART_BOUNCE], live.parts[PART_BOUNCE], numbers * sizeof(double)));
    double seen[2] = {(double)live.named[0].open[texel_at(&lit, 0, (Vec){{1, 0, 5}})], (double)live.named[0].open[texel_at(&lit, 0, (Vec){{7, 0, 5}})]};
    CHECK(seen[0] == 0 && seen[1] == 1);
}

static void lights_that_meet_never_share_a_channel(void)
{
    Scene scene = room();
    LightProfile profile = made_profile(1, 16, 0);
    made_lamp(&profile, "above", (Vec){{5, 4, 5}})->live = true;
    Lamp *under = made_lamp(&profile, "under", (Vec){{2.5, 0.5, 5}});
    under->live = true;
    under->range = 6;
    Lit lit = lit_open(&scene, &profile);
    int channels[NAMED];
    Layers layers = layers_bake(&lit);
    layers_channels(&layers, channels);
    CHECK(channels[0] == 0 && channels[1] == 1 && channels[2] == -1); /* the slab keeps them apart, and they still meet */
    profile.lamp_count = 0;
    for (int i = 0; i < 2; i++) {
        Lamp *far = made_lamp(&profile, i ? "b" : "a", (Vec){{i ? 9 : 1, 0.5, 5}});
        far->live = true;
        far->range = 1.5;
    }
    layers = layers_bake(&lit);
    layers_channels(&layers, channels);
    CHECK(channels[0] == 0 && channels[1] == 0);
    static const char *const names[] = {"l0", "l1", "l2", "l3", "l4"};
    profile.lamp_count = 0;
    for (size_t i = 0; i < COUNT(names); i++) {
        made_lamp(&profile, names[i], (Vec){{5, 4, 5}})->live = true;
    }
    layers = layers_bake(&lit);
    REFUSED("all four channels", layers_channels(&layers, channels));
}

static void the_dark_floor_shows_as_the_profile_asks(void)
{
    Scene scene = room();
    LightProfile profile = made_profile(1, 16, 1);
    add_sun(&profile, DOWN, 0.5);
    profile.sky = (Vec){{0.02, 0.02, 0.02}};
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    double ratio, exposure = layers_judge(&layers, &profile, 0.2, &ratio);
    Weighed *rows = mem(layers.sample_count, sizeof *rows);
    for (size_t i = 0; i < layers.sample_count; i++) {
        Vec light = {0};
        for (size_t p = 0; p < PARTS; p++) {
            light = vec_add(light, texel_light(layers.parts[p], layers.samples[i]));
        }
        rows[i] = (Weighed){look_luma(look_shown(light, exposure, profile.ceiling)), layers.weights[i]};
    }
    CHECK(ratio > 1 && fabs(look_floor_of(rows, layers.sample_count, 5) - 0.1) < 1e-6);
    profile.most_ratio = 1.5;
    REFUSED("and the profile allows 1 to 1.5", (void)layers_judge(&layers, &profile, 0.2, &ratio));
}

TestList light_tests(void)
{
    static const Test tests[] = {
        {"only_a_lift_of_the_level_moves", only_a_lift_of_the_level_moves},
        {"every_still_part_holds_light_off_from_both_sides", every_still_part_holds_light_off_from_both_sides},
        {"the_tree_meets_what_a_plain_search_meets", the_tree_meets_what_a_plain_search_meets},
        {"of_two_triangles_in_one_place_the_first_is_hit", of_two_triangles_in_one_place_the_first_is_hit},
        {"a_hole_of_a_picture_lets_a_ray_pass", a_hole_of_a_picture_lets_a_ray_pass},
        {"a_material_of_a_file_is_white_by_default_and_never_loses_a_hole", a_material_of_a_file_is_white_by_default_and_never_loses_a_hole},
        {"every_number_is_worked_on_once_and_a_refusal_comes_back", every_number_is_worked_on_once_and_a_refusal_comes_back},
        {"no_light_from_behind_a_wall_reaches_its_rim", no_light_from_behind_a_wall_reaches_its_rim},
        {"a_rounded_normal_that_looks_away_throws_no_shadow", a_rounded_normal_that_looks_away_throws_no_shadow},
        {"a_lamp_fades_to_its_range_and_a_spot_to_its_cone", a_lamp_fades_to_its_range_and_a_spot_to_its_cone},
        {"the_shade_under_a_ramp_runs_on_to_its_landing", the_shade_under_a_ramp_runs_on_to_its_landing},
        {"the_side_of_a_ramp_throws_a_soft_edge_on_the_floor", the_side_of_a_ramp_throws_a_soft_edge_on_the_floor},
        {"walls_take_the_shade_of_a_near_part_as_floors_do", walls_take_the_shade_of_a_near_part_as_floors_do},
        {"a_hard_shadow_crosses_from_ramp_to_landing_without_a_gap", a_hard_shadow_crosses_from_ramp_to_landing_without_a_gap},
        {"two_pieces_of_a_floor_meet_in_the_same_light", two_pieces_of_a_floor_meet_in_the_same_light},
        {"a_deck_shades_its_floor_from_every_lamp_over_it", a_deck_shades_its_floor_from_every_lamp_over_it},
        {"a_floor_is_covered_by_a_deck_and_not_by_a_ceiling", a_floor_is_covered_by_a_deck_and_not_by_a_ceiling},
        {"a_roof_blocks_a_sun_and_a_low_sun_gives_less", a_roof_blocks_a_sun_and_a_low_sun_gives_less},
        {"the_edge_of_a_shadow_is_blended_and_the_rest_stays", the_edge_of_a_shadow_is_blended_and_the_rest_stays},
        {"a_sheet_is_lit_from_the_side_of_the_level", a_sheet_is_lit_from_the_side_of_the_level},
        {"a_floor_with_a_step_on_its_middle_is_lit_from_above", a_floor_with_a_step_on_its_middle_is_lit_from_above},
        {"a_face_shrunk_to_one_point_draws_nothing_and_stops_no_bake",
         a_face_shrunk_to_one_point_draws_nothing_and_stops_no_bake},
        {"a_deck_under_the_open_sky_is_lit_from_above", a_deck_under_the_open_sky_is_lit_from_above},
        {"the_floor_under_a_pillar_takes_the_light_beside_it", the_floor_under_a_pillar_takes_the_light_beside_it},
        {"near_surfaces_hold_the_sky_off_unless_contact_is_zero", near_surfaces_hold_the_sky_off_unless_contact_is_zero},
        {"light_comes_back_once_for_each_round", light_comes_back_once_for_each_round},
        {"a_glowing_texture_shines_and_lights_its_surroundings", a_glowing_texture_shines_and_lights_its_surroundings},
        {"any_number_of_threads_gives_the_same_light", any_number_of_threads_gives_the_same_light},
        {"a_live_lamp_leaves_the_lamps_and_keeps_its_visibility", a_live_lamp_leaves_the_lamps_and_keeps_its_visibility},
        {"lights_that_meet_never_share_a_channel", lights_that_meet_never_share_a_channel},
        {"the_dark_floor_shows_as_the_profile_asks", the_dark_floor_shows_as_the_profile_asks},
    };
    return (TestList){tests, COUNT(tests)};
}
