/* The port witness on an arena made in code. */
#include <math.h>

#include "facts.h"
#include "test.h"

static const char BASE[] = "levels/demo/hall";

/* One triangle on the floor for each node: a scenery object that is placed twice, and a lift. paint is that of each corner, or NULL. */
static Bytes made_mesh(const char *object, size_t variations, const Vec *paint)
{
    Glb glb = glb_new();
    const double corners[] = {0, 0, 0, 0, 0, 1, 1, 0, 0}, ups[] = {0, 1, 0, 0, 1, 0, 0, 1, 0}, uvs[6] = {0}, order[] = {0, 1, 2};
    Doubles places = {0}, normals = {0}, texels = {0}, faces = {0};
    for (size_t i = 0; i < 9; i++) {
        PUSH(&places, corners[i]);
        PUSH(&normals, ups[i]);
    }
    for (size_t i = 0; i < 6; i++) {
        PUSH(&texels, uvs[i]);
    }
    for (size_t i = 0; i < 3; i++) {
        PUSH(&faces, order[i]);
    }
    Json *attributes = JSON_NEW({"POSITION", glb_add(&glb, &places, "VEC3", FORM_F32, GL_VERTICES)},
                                {"NORMAL", glb_add(&glb, &normals, "VEC3", FORM_F32, GL_VERTICES)},
                                {"TEXCOORD_0", glb_add(&glb, &texels, "VEC2", FORM_F32, GL_VERTICES)});
    if (paint) {
        Doubles colors = {0};
        for (size_t i = 0; i < 9; i++) {
            PUSH(&colors, paint->v[i % 3]);
        }
        json_set(attributes, "COLOR_0", glb_add(&glb, &colors, "VEC3", FORM_F32, GL_VERTICES));
    }
    Json *part = JSON_NEW({"attributes", attributes}, {"indices", glb_add(&glb, &faces, "SCALAR", FORM_U16, GL_INDICES)}, {"material", json_int(0)});
    Json *parts = json_list(), *meshes = json_list(), *nodes = json_list(), *materials = json_list(), *images = json_list();
    json_push(parts, part);
    json_push(meshes, JSON_NEW({"name", json_text(object)}, {"primitives", parts}));
    for (int i = 0; i < 3; i++) {
        const double matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5.0 * i, 0, 0, 1};
        Json *node = JSON_NEW({"mesh", json_int(0)}, {"matrix", json_floats(matrix, 16)});
        if (i == 2) {
            json_set(node, "name", json_text("lift7"));
        }
        json_push(nodes, node);
    }
    for (size_t i = 0; i < variations; i++) {
        json_push(images, json_text("textures/demo/0032.png"));
    }
    Json *extras = JSON_NEW({"image", json_text("textures/demo/0032.png")}, {"mirror_s", json_bool(false)}, {"variations", images});
    json_push(materials, JSON_NEW({"name", json_text("tex0032")}, {"extras", extras}));
    return glb_finish(&glb, JSON_NEW({"meshes", meshes}, {"nodes", nodes}, {"materials", materials}));
}

static Json *read_text(const char *value) { return json_read((Bytes){(const uint8_t *)value, strlen(value)}, "made"); }

static Pack painted_pack(const char *object, size_t variations, const Vec *paint)
{
    static const uint8_t pixels[] = {10, 20, 30, 255, 0, 0, 0, 255};
    static const char level[] = "{\"geometry\":\"levels/demo/hall/level.glb\",\"lifts\":[{\"instance\":7,\"node\":\"lift7\",\"speed\":2,"
                                "\"stops\":[[0,0,0],[0,0,8]],\"rest\":[1,0],\"leaves\":[\"timed\",\"empty\"]}],"
                                "\"starts\":[{\"position\":[1,2,3],\"yaw\":-3}]}";
    static const char lights[] = "{\"authentic\":{\"ambient\":[0.2,0.2,0.2],\"lights\":[{\"type\":\"directional\",\"color\":[1,0.5,0],"
                                 "\"intensity\":1,\"direction\":[0,-1,0]}]}}";
    ZipFiles files = {0};
    PUSH(&files, (ZipFile){text("%s/level.json", BASE), {(const uint8_t *)level, strlen(level)}});
    PUSH(&files, (ZipFile){text("%s/lights.json", BASE), {(const uint8_t *)lights, strlen(lights)}});
    PUSH(&files, (ZipFile){text("%s/level.glb", BASE), made_mesh(object, variations, paint)});
    PUSH(&files, (ZipFile){"textures/demo/0032.png", png_write(2, 1, pixels)});
    return facts_pack(&files);
}

static Pack made_pack(const char *object, size_t variations) { return painted_pack(object, variations, nullptr); }

static bool numbers_are(const Json *facts, const char *name, const double *want, size_t count)
{
    double found[4];
    json_numbers(json_get(facts, name), found, count);
    for (size_t i = 0; i < count; i++) {
        if (fabs(found[i] - want[i]) > 1e-9) {
            return false;
        }
    }
    return true;
}

static void an_arena_gives_its_lifts_starts_textures_and_light(void)
{
    Pack pack = made_pack("object9", 1);
    const Json *said = facts_of(&pack, BASE), *facts = json_get(said, "facts");
    CHECK(!strcmp(json_get_text(said, "schema"), "cakeunbake.witness/1") && facts->count == 7);
    CHECK(numbers_are(facts, "lift.travel.7", (double[]){0, 0, 8}, 3) && numbers_are(facts, "lift.rest.7", (double[]){1, 0}, 2));
    CHECK(json_get_number(facts, "lift.seconds.7") == 4 && !strcmp(json_get_text(facts, "lift.leaves.7"), "timed, empty"));
    CHECK(numbers_are(facts, "start.0", (double[]){1, 2, 3, 3}, 4));
    const Json *picture = json_get(facts, "texture.32");
    CHECK(json_get_int(picture, "width") == 2 && json_get_int(picture, "height") == 1);
    CHECK(!strcmp(json_get_text(picture, "rgba"), "0a141eff000000ff"));
    CHECK(numbers_are(facts, "light.9", (double[]){255, 178.5, 51}, 3)); /* the floor looks at the light */
}

static void a_wall_away_from_the_light_has_the_ambient_alone(void)
{
    const Json *rig = json_get(read_text("{\"a\":{\"ambient\":[0.2,0.4,0.6],\"lights\":[{\"type\":\"directional\",\"color\":[1,1,1],"
                                         "\"intensity\":1,\"direction\":[0,-1,0]}]}}"), "a");
    Vec below = facts_lit((Vec){{0, -1, 0}}, rig);
    CHECK(fabs(below.v[0] - 51) < 1e-9 && fabs(below.v[1] - 102) < 1e-9 && fabs(below.v[2] - 153) < 1e-9);
    REFUSED("no directional light", (void)facts_lit((Vec){0}, read_text("{\"ambient\":[0,0,0],\"lights\":[]}")));
}

static void the_paint_of_a_corner_multiplies_its_light(void)
{
    Pack pack = painted_pack("object9", 1, &(Vec){{0.5, 1, 6}});
    const Json *facts = json_get(facts_of(&pack, BASE), "facts");
    CHECK(numbers_are(facts, "light.9", (double[]){127.5, 178.5, 255}, 3)); /* 51 times 6 is cut */
}

static void what_the_check_cannot_judge_is_refused(void)
{
    Pack pack = made_pack("object9", 1), two = made_pack("object9", 2), odd = made_pack("wall", 1);
    REFUSED("MODINSTALLER_MAPS=ON", (void)facts_of(&pack, "levels/demo/none"));
    REFUSED("shows 2 pictures", (void)facts_of(&two, BASE));
    REFUSED("wall is no object", (void)facts_of(&odd, BASE));
}

TestList facts_tests(void)
{
    static const Test tests[] = {
        {"an_arena_gives_its_lifts_starts_textures_and_light", an_arena_gives_its_lifts_starts_textures_and_light},
        {"a_wall_away_from_the_light_has_the_ambient_alone", a_wall_away_from_the_light_has_the_ambient_alone},
        {"the_paint_of_a_corner_multiplies_its_light", the_paint_of_a_corner_multiplies_its_light},
        {"what_the_check_cannot_judge_is_refused", what_the_check_cannot_judge_is_refused},
    };
    return (TestList){tests, COUNT(tests)};
}
