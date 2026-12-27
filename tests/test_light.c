/* The light bake on a walkway built in code: a floor in two pieces, a ramp that climbs to a landing, a pillar and a lift. Every part is a
 * node of its own, as in a level, so no two of them share a chart. */
#include <math.h>

#include "core/light_bake.h"
#include "core/rays.h"
#include "test.h"

static const char BASE[] = "levels/demo/walk";
static const double RAMP[4] = {8, 11, 6, 14}; /* x from and to, then z of its top and of its foot */
static const double HIGH = 4;                 /* of the landing */

typedef struct {
    Vec corner[4];
    const char *name; /* of its node, or NULL */
    bool turned;      /* the faces look to the other side */
} Part;

/* A sheet that lies at one height along z0 and at another along z1. */
static Part sheet(double x0, double x1, double z0, double z1, double y0, double y1, const char *name)
{
    return (Part){{{{x0, y0, z0}}, {{x0, y1, z1}}, {{x1, y1, z1}}, {{x1, y0, z0}}}, name, false};
}

static Bytes made_level(const Part *parts, size_t count)
{
    Glb glb = glb_new();
    Json *meshes = json_list(), *nodes = json_list(), *materials = json_list();
    for (size_t p = 0; p < count; p++) {
        Doubles positions = {0}, normals = {0}, uvs = {0}, faces = {0};
        Vec cross = triangle_normal(parts[p].corner), normal = vec_scaled(cross, (parts[p].turned ? -1 : 1) / vec_length(cross));
        for (size_t i = 0; i < 12; i++) {
            PUSH(&positions, parts[p].corner[i / 3].v[i % 3]);
            PUSH(&normals, normal.v[i % 3]);
        }
        for (size_t i = 0; i < 8; i++) {
            PUSH(&uvs, 0);
        }
        static const int order[2][6] = {{0, 1, 2, 0, 2, 3}, {0, 2, 1, 0, 3, 2}};
        for (size_t i = 0; i < 6; i++) {
            PUSH(&faces, order[parts[p].turned][i]);
        }
        Json *attributes = JSON_NEW({"POSITION", glb_add(&glb, &positions, "VEC3", FORM_F32, GL_VERTICES)},
                                    {"NORMAL", glb_add(&glb, &normals, "VEC3", FORM_F32, GL_VERTICES)},
                                    {"TEXCOORD_0", glb_add(&glb, &uvs, "VEC2", FORM_F32, GL_VERTICES)});
        Json *primitives = json_list();
        json_push(primitives, JSON_NEW({"attributes", attributes}, {"material", json_int(0)},
                                       {"indices", glb_add(&glb, &faces, "SCALAR", FORM_U32, GL_INDICES)}));
        json_push(meshes, JSON_NEW({"primitives", primitives}));
        static const double same[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        Json *node = JSON_NEW({"mesh", json_int((int64_t)p)}, {"matrix", json_floats(same, 16)});
        if (parts[p].name) {
            json_set(node, "name", json_text(parts[p].name));
        }
        json_push(nodes, node);
    }
    Json *surface = JSON_NEW({"baseColorFactor", json_floats((double[]){0.5, 0.5, 0.5, 1}, 4)}, {"metallicFactor", json_int(0)},
                             {"roughnessFactor", json_int(1)});
    json_push(materials, JSON_NEW({"name", json_text("grey")}, {"pbrMetallicRoughness", surface}));
    return glb_finish(&glb, JSON_NEW({"meshes", meshes}, {"nodes", nodes}, {"materials", materials}));
}

enum { WEST, EAST, SLOPE, LANDING, PILLAR, LIFT, PARTS };

/* The walkway. Its still parts have names, as an importer may give them, and only the lift moves. */
static void walkway(Part out[static PARTS], bool turned)
{
    out[WEST] = sheet(0, 10, 0, 20, 0, 0, nullptr);
    out[EAST] = sheet(10, 20, 0, 20, 0, 0, "floor-east");
    out[SLOPE] = sheet(RAMP[0], RAMP[1], RAMP[2], RAMP[3], HIGH, 0, "ramp");
    out[LANDING] = sheet(RAMP[0], RAMP[1], 2, RAMP[2], HIGH, HIGH, "landing");
    out[PILLAR] = (Part){{{{15, 0, 9}}, {{15, 0, 10}}, {{15, 6, 10}}, {{15, 6, 9}}}, "pillar", false};
    out[LIFT] = sheet(2, 5, 14, 17, 3, 3, "lift1");
    for (size_t i = SLOPE; i <= PILLAR; i++) {
        out[i].turned = turned;
    }
}

static Json *lifts_of(const char *node)
{
    Json *lifts = json_list();
    json_push(lifts, JSON_NEW({"node", json_text(node)}));
    return JSON_NEW({"lifts", lifts});
}

static Pack pack_of(const Source *source, bool turned)
{
    Part parts[PARTS];
    walkway(parts, turned);
    Pack pack = pack_new("demo", source, "demo", "1");
    pack_add_from(&pack, text("%s/level.glb", BASE), made_level(parts, PARTS), JSON_NEW({"overlay", json_text("made")}));
    return pack;
}

static void only_a_lift_of_the_level_moves(void)
{
    Source source = made_source();
    Pack pack = pack_of(&source, false);
    const char *geometry = text("%s/level.glb", BASE);
    Scene scene = scene_read(&pack, geometry, lifts_of("lift1"), nullptr, 0);
    CHECK(scene.instance_count == PARTS);
    for (size_t i = 0; i < scene.instance_count; i++) {
        CHECK(scene.instances[i].flags == (i == LIFT ? SCENE_MOVING : 0));
    }
    scene = scene_read(&pack, geometry, JSON_NEW({"name", json_text("walk")}), nullptr, 0);
    for (size_t i = 0; i < scene.instance_count; i++) {
        CHECK(!scene.instances[i].flags);
    }
    REFUSED("names 1 lifts and draws 0", (void)scene_read(&pack, geometry, lifts_of("lift2"), nullptr, 0));
}

static bool blocked(const Tracer *tracer, Vec from, Vec to)
{
    Hit hit;
    return tracer_hit(tracer, from, vec_minus(to, from), 1, true, &hit);
}

/* A cartridge draws only the side that a player sees, so a part may look either way. */
static void every_still_part_holds_light_off_from_both_sides(void)
{
    Source source = made_source();
    for (int turned = 0; turned < 2; turned++) {
        Pack pack = pack_of(&source, turned);
        Scene scene = scene_read(&pack, text("%s/level.glb", BASE), lifts_of("lift1"), nullptr, 0);
        SceneFaces faces = scene_faces(&scene);
        const Tracer *tracer = tracer_open(&scene, &faces);
        for (int i = 0; i < 230; i++) {
            Vec under = {{9.5, 0.01, 2.2 + 0.05 * i}}, over = {{9.5, 9, 2.2 + 0.05 * i}}; /* the landing, the crease and the ramp */
            CHECK(blocked(tracer, under, over) && blocked(tracer, over, under));
        }
        CHECK(blocked(tracer, (Vec){{14, 3, 9.5}}, (Vec){{16, 3, 9.5}}) && blocked(tracer, (Vec){{16, 3, 9.5}}, (Vec){{14, 3, 9.5}}));
        CHECK(!blocked(tracer, (Vec){{3.5, 0.01, 15.5}}, (Vec){{3.5, 9, 15.5}})); /* the bake does not know where the lift stands */
    }
}

static Json *rig(Json *lights)
{
    return JSON_NEW({"ambient", json_floats((double[]){0.4, 0.4, 0.4}, 3)}, {"lights", lights});
}

/* The baked picture and where each corner of each triangle lies in it. */
typedef struct {
    Picture picture;
    Bytes corners;
} Baked;

static Baked bake(const Source *source, Vec lamp, double radius)
{
    Pack pack = pack_of(source, false);
    Json *lights = json_list(), *intensities = json_list();
    json_push(lights, JSON_NEW({"type", json_text("point")}, {"shadow", json_bool(true)}, {"position", json_floats(lamp.v, 3)}));
    json_push(intensities, json_int(50));
    Json *lamps = JSON_NEW({"color", json_floats((double[]){1, 1, 1}, 3)}, {"intensities", intensities}, {"radius", json_float(radius)},
                           {"range", json_int(60)});
    Json *spec = JSON_NEW({"lamps", lamps}, {"ambient", json_floats((double[]){0.001, 0.001, 0.001}, 3)}, {"reach", json_int(3)},
                          {"texels_per_metre", json_int(4)}, {"rays", json_int(4)}, {"bounces", json_int(0)});
    LevelFiles files = {.base = BASE, .level = lifts_of("lift1")};
    Json *sources = json_list();
    json_push(sources, JSON_NEW({"overlay", json_text("made")}));
    light_bake_add(&pack, &files, spec, JSON_NEW({"authentic", rig(json_list())}, {"dynamic", rig(lights)}), sources);
    return (Baked){png_read(pack_bytes(&pack, "textures/demo/walk_lightmap.png")), pack_bytes(&pack, text("%s/lightmap.bin", BASE))};
}

/* What a part shows at a share of the way along its first and its last side, blended as the renderer does it. */
static double shows(const Baked *baked, size_t part, double along, double across)
{
    /* The triangles of a part are 0 1 2 and 0 2 3. The four corners span a rectangle, so three of them place it. */
    size_t first = 12 + (size_t)8 * 6 * part;
    double origin[2], side[2], other[2];
    for (size_t k = 0; k < 2; k++) {
        origin[k] = le_float(baked->corners, first + 4 * k);
        side[k] = le_float(baked->corners, first + 8 + 4 * k) - origin[k];
        other[k] = le_float(baked->corners, first + 40 + 4 * k) - origin[k];
    }
    double x = (origin[0] + along * side[0] + across * other[0]) * (double)baked->picture.width - 0.5;
    double y = (origin[1] + along * side[1] + across * other[1]) * (double)baked->picture.height - 0.5, sum = 0;
    size_t left = (size_t)fmax(floor(x), 0), top = (size_t)fmax(floor(y), 0);
    double right = x - (double)left, down = y - (double)top;
    for (size_t i = 0; i < 4; i++) {
        size_t column = left + i % 2, row = top + i / 2;
        column = column < baked->picture.width ? column : baked->picture.width - 1;
        row = row < baked->picture.height ? row : baked->picture.height - 1;
        sum += (i % 2 ? right : 1 - right) * (i / 2 ? down : 1 - down) * baked->picture.rgba[4 * (row * baked->picture.width + column)];
    }
    return sum / 255;
}

/* A floor place, of the piece that holds it. */
static double floor_at(const Baked *baked, double x, double z)
{
    return x < 10 ? shows(baked, WEST, z / 20, x / 10) : shows(baked, EAST, z / 20, (x - 10) / 10);
}

static void the_shadow_of_a_ramp_runs_on_under_its_landing(void)
{
    Source source = made_source();
    Baked baked = bake(&source, (Vec){{9.5, 12, 8}}, 0.05);
    double beside = floor_at(&baked, 3, 8);
    CHECK(beside > 0.2);
    for (int i = 0; i < 110; i++) { /* from the landing over the crease to the foot */
        CHECK(floor_at(&baked, 9.3, 1.5 + 0.1 * i) < 0.35 * beside);
    }
    CHECK(floor_at(&baked, 3.5, 15.5) > 0.5 * beside); /* the lift throws none */
}

static void two_pieces_of_a_floor_meet_in_the_same_light(void)
{
    Source source = made_source();
    const Vec lamps[] = {{{4, 7, 9}}, {{3, 7, 10}}, {{16, 9, 16}}}; /* each throws the edge of the ramp across the border */
    for (size_t i = 0; i < COUNT(lamps); i++) {
        /* The two borders lie on one line, so they may differ by less than two texels beside each other inside a piece do. */
        Baked baked = bake(&source, lamps[i], 0.3);
        double seam = 0, inside = 0, texel = 1 / 41.0;
        for (int row = 0; row < 82; row++) {
            double z = row / 81.0, west = shows(&baked, WEST, z, 1), east = shows(&baked, EAST, z, 0);
            seam += fabs(west - east);
            inside += (fabs(west - shows(&baked, WEST, z, 1 - texel)) + fabs(east - shows(&baked, EAST, z, texel))) / 2;
        }
        CHECK(inside > 0.5 && seam < 0.15 * inside);
    }
}

static void a_ramp_and_its_landing_meet_in_the_light_of_their_slopes(void)
{
    Source source = made_source();
    Vec lamp = {{9.5, 12, 8}};
    Baked baked = bake(&source, lamp, 0.05);
    for (int i = 1; i < 10; i++) {
        double part = i / 10.0;
        /* The crease has one place and two normals, so its light differs by the two cosines alone. */
        double ramp = shows(&baked, SLOPE, 0, part), landing = shows(&baked, LANDING, 1, part);
        Vec way = vec_minus(lamp, (Vec){{RAMP[0] + part * (RAMP[1] - RAMP[0]), HIGH, RAMP[2]}}), slope = {{0, 8 / sqrt(80), 4 / sqrt(80)}};
        double wanted = way.v[1] / vec_dot(way, slope);
        double light[2] = {ramp * ramp / (1 - ramp * ramp), landing * landing / (1 - landing * landing)}; /* the shoulder undone */
        CHECK(fabs(light[1] / light[0] - wanted) < 0.12 * wanted);
    }
}

TestList light_tests(void)
{
    static const Test tests[] = {
        {"only_a_lift_of_the_level_moves", only_a_lift_of_the_level_moves},
        {"every_still_part_holds_light_off_from_both_sides", every_still_part_holds_light_off_from_both_sides},
        {"the_shadow_of_a_ramp_runs_on_under_its_landing", the_shadow_of_a_ramp_runs_on_under_its_landing},
        {"two_pieces_of_a_floor_meet_in_the_same_light", two_pieces_of_a_floor_meet_in_the_same_light},
        {"a_ramp_and_its_landing_meet_in_the_light_of_their_slopes", a_ramp_and_its_landing_meet_in_the_light_of_their_slopes},
    };
    return (TestList){tests, COUNT(tests)};
}
