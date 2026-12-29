/* The look of baked light, the colours of the light before, the profiles and the files that the game reads. */
#include <math.h>

#include "core/assets.h"
#include "core/light_air.h"
#include "core/light_level.h"
#include "core/light_look.h"
#include "core/schema.h"
#include "core/sha256.h"
#include "made.h"
#include "test.h"

static bool near(double a, double b, double by) { return fabs(a - b) <= by; }

/* --- the look --- */

static void dark_light_shows_as_it_is_and_bright_light_stays_below_the_ceiling(void)
{
    static const double values[] = {0, 0.02, 0.2, 0.735, 1};
    for (size_t i = 0; i < COUNT(values); i++) {
        CHECK(near(look_encoded(look_decoded(values[i])), values[i], 1e-6));
    }
    CHECK(near(look_shown((Vec){{look_decoded(0.5) / 2, 0, 0}}, 2, 0.9).v[0], 0.5, 1e-6));
    Vec same = look_bend((Vec){{0.54, 0.1, 0}}, 0.9), bent = look_bend((Vec){{8, 4, 0}}, 0.9);
    CHECK(same.v[0] == 0.54 && same.v[1] == 0.1 && near(bent.v[0], 0.9, 1e-6) && near(bent.v[1], bent.v[0] / 2, 1e-9) && bent.v[2] == 0);
    double before = 0;
    for (int i = 0; i < 400; i++) {
        double now = look_bend((Vec){{0.01 * i, 0, 0}}, 0.9).v[0];
        CHECK(now >= before && now <= 0.9);
        before = now;
    }
}

static void the_dark_floor_is_measured_by_surface_and_not_by_count(void)
{
    static const Weighed rows[] = {{0.9, 90}, {0.1, 5}, {0.5, 5}};
    static const double percents[] = {5, 6, 50}, wanted[] = {0.1, 0.5, 0.9};
    for (size_t i = 0; i < 3; i++) {
        Weighed copy[3];
        memcpy(copy, rows, sizeof rows);
        CHECK(look_floor_of(copy, 3, percents[i]) == wanted[i]);
    }
    REFUSED("needs a surface", (void)look_floor_of((Weighed[]){{1, 0}}, 1, 5));
    /* More bright surface changes the mean and leaves the floor. */
    Weighed few[] = {{0.02, 50}, {5, 50}}, many[] = {{0.02, 10}, {5, 90}};
    double exposure = look_expose(few, 2, 5, 0.1, 1);
    CHECK(near(exposure, look_expose(many, 2, 5, 0.1, 1), 1e-12) && near(look_shown((Vec){{0.02, 0, 0}}, exposure, 1).v[0], 0.1, 1e-6));
    REFUSED("get no light", (void)look_expose((Weighed[]){{0, 1}}, 1, 5, 0.1, 0.9));
    REFUSED("between black and the bend", (void)look_expose((Weighed[]){{1, 1}}, 1, 5, 0, 0.9));
    REFUSED("between black and the bend", (void)look_expose((Weighed[]){{1, 1}}, 1, 5, 0.8, 0.9));
}

static void key_to_fill_counts_the_surface_that_key_light_reaches(void)
{
    static const Vec key[] = {{{4, 4, 4}}, {{0, 0, 0}}}, fill[] = {{{1, 1, 1}}, {{9, 9, 9}}};
    static const double weights[] = {1, 5};
    CHECK(near(look_key_to_fill(key, fill, weights, 2), 4, 1e-9));
    REFUSED("reach no surface", (void)look_key_to_fill(key + 1, fill, weights, 1));
}

static void a_beam_fades_and_a_dim_channel_shows_as_in_the_old_game(void)
{
    CHECK(look_beam(1, 0.9, 0.7) == 1 && look_beam(0, 0.9, 0.7) == 0 && near(look_beam(0.8, 0.9, 0.7), 0.5, 1e-9));
    CHECK(look_sky(0, 1) == 0 && look_sky(0, 0) == 1 && look_sky(0.5, 1) == 0.5);
    static const double paints[] = {0, 0.0005, 0.003, 0.06, 0.46, 1}, vertices[] = {0, 0.02, 0.2, 0.65, 1};
    for (size_t i = 0; i < COUNT(paints) * COUNT(vertices); i++) {
        double paint = paints[i / COUNT(vertices)], vertex = vertices[i % COUNT(vertices)], light = look_brings_back(vertex, paint);
        CHECK(near(look_encoded(paint) * vertex, look_encoded(light * paint), 1e-6));
        CHECK(light >= look_decoded(vertex) - 1e-9 && light <= vertex + 1e-9);
    }
}

/* --- the colours of the light before --- */

static void a_brightness_is_bent_into_the_range_of_the_old_light(void)
{
    static const double ratios[] = {0, 1e-6, 0.1, 0.3, 0.6, 1, 1.2, 50};
    double before = 0;
    for (size_t i = 0; i < COUNT(ratios); i++) {
        double held = keep_held(ratios[i], 0.3, 1.3);
        CHECK(held >= before && held >= 0.3 && held <= 1.3);
        before = held;
    }
    CHECK(keep_held(1, 0.3, 1.3) == 1 && near(keep_held(0.95, 0.3, 1.3), 0.95, 1e-3) && keep_held(0.3, 0.3, 1.3) < 0.5);
    static const Keeping keeping = {.least = 0.2, .dark = 0.7};
    CHECK(keep_depth(0, &keeping) == 0.7 && near(keep_depth(0.125, &keeping), 0.45, 1e-9) && near(keep_depth(0.9, &keeping), 0.2, 1e-9));
}

static void a_room_without_a_lamp_gets_its_share(void)
{
    static const Vec dark = {{1, 1, 1}}, lit = {{61, 1, 1}};
    const RoomPlace places[] = {{dark, 0, 2, 0.05, 0.3}, {lit, 0, 5, 0.3, 0.3}};
    Rooms rooms = rooms_measure(places, 2, 5, 0.5);
    CHECK(near(rooms_gain(&rooms, dark, 0), 3, 1e-9) && rooms_gain(&rooms, lit, 0) == 1);
    CHECK(rooms_gain(&rooms, (Vec){{500, 0, 0}}, 0) == 1 && rooms_gain(&rooms, (Vec){{-500, 0, 0}}, 0) == 1);
    /* A dark ceiling does not hide behind its floor. */
    const RoomPlace sides[] = {{dark, 0, 1, 0.3, 0.3}, {dark, 1, 1, 0.05, 0.3}};
    rooms = rooms_measure(sides, 2, 5, 0.5);
    CHECK(rooms_gain(&rooms, dark, 0) == 1 && near(rooms_gain(&rooms, dark, 1), 3, 1e-9));
    /* One dark tile hides in a bright room, and not among single tiles. */
    RoomPlace tiles[4] = {{{{1, 0, 1}}, 0, 1, 0.05, 0.3}};
    for (int i = 1; i < 4; i++) {
        tiles[i] = (RoomPlace){{{1 + 4 * i, 0, 1}}, 0, 1, 0.3, 0.3};
    }
    rooms = rooms_measure(tiles, 4, 5, 0.5);
    CHECK(rooms_gain(&rooms, tiles[0].at, 0) < 2);
    rooms = rooms_measure(tiles, 4, 2.5, 0.56);
    CHECK(near(rooms_gain(&rooms, tiles[0].at, 0), 3.36, 1e-9));
}

static void the_lower_side_of_water_finds_its_upper_side(void)
{
    Scene scene = made_scene();
    Part water = made_sheet(0, 4, 0, 6, 1, 1), alone = made_sheet(10, 14, 0, 6, 1, 1);
    made_add(&scene, water, 0);
    water.turned = alone.turned = true;
    made_add(&scene, water, 0);
    made_add(&scene, alone, 0);
    Charts charts = charts_make(&scene.faces, 2);
    const size_t *sheets = keep_sheets(&charts);
    size_t found = 0;
    for (size_t i = 0; i < LIGHT_WIDTH * charts.height; i++) {
        found += sheets[i] != SIZE_MAX;
    }
    const Chart *lower = &charts.items[1];
    CHECK(found == chart_size(lower));
    for (int i = 0; i < lower->size[0] * lower->size[1]; i++) {
        int x = i % lower->size[0], y = i / lower->size[0];
        size_t upper = sheets[chart_texel(lower, x, y)];
        int u = (int)(upper % LIGHT_WIDTH) - charts.items[0].corner[0], v = (int)(upper / LIGHT_WIDTH) - charts.items[0].corner[1];
        Vec away = vec_minus(chart_plane(&charts, lower, x, y), chart_plane(&charts, &charts.items[0], u, v));
        CHECK(vec_length(away) < 0.36);
    }
}

/* A closed room of 8 by 8 metres, 4 high, whose floor stands in blue light and whose walls stand in red. */
static Scene box_room(void)
{
    static const double w = 8, h = 4;
    Scene scene = made_scene();
    Part ceiling = made_sheet(0, w, 0, w, h, h);
    ceiling.turned = true;
    made_add(&scene, made_sheet(0, w, 0, w, 0, 0), 0);
    made_add(&scene, ceiling, 0);
    made_add(&scene, (Part){{{{0, 0, 0}}, {{w, 0, 0}}, {{w, h, 0}}, {{0, h, 0}}}, false}, 0);
    made_add(&scene, (Part){{{{w, 0, w}}, {{0, 0, w}}, {{0, h, w}}, {{w, h, w}}}, false}, 0);
    made_add(&scene, (Part){{{{0, 0, w}}, {{0, 0, 0}}, {{0, h, 0}}, {{0, h, w}}}, false}, 0);
    made_add(&scene, (Part){{{{w, 0, 0}}, {{w, 0, w}}, {{w, h, w}}, {{w, h, 0}}}, false}, 0);
    return scene;
}

static OldLight *old_light(const Scene *scene)
{
    OldLight *out = mem(scene->faces.count, sizeof *out);
    for (size_t i = 0; i < 3 * scene->faces.count; i++) {
        out[i / 3].corner[i % 3] = i / 3 < 2 ? (Vec){{0.2, 0.3, 0.8}} : (Vec){{0.7, 0.3, 0.2}};
    }
    return out;
}

static LightProfile keeping_profile(void)
{
    LightProfile profile = made_profile(2, 32, 2);
    made_lamp(&profile, "lamp", (Vec){{2, 3, 2}});
    profile.sky = profile.ground = (Vec){{0.01, 0.01, 0.01}};
    profile.keeps = true;
    profile.keeping = (Keeping){.least = 0.2, .dark = 0.6, .most = 1.5, .mean = 0.95};
    return profile;
}

static void a_level_keeps_the_hue_and_the_mean_of_its_old_light(void)
{
    Scene scene = box_room();
    LightProfile profile = keeping_profile();
    const OldLight *old = old_light(&scene);
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    double exposure = 1.7, shown = 0, showed = 0;
    light_keep(&lit, &layers, old, exposure, nullptr, 0);
    double least = INFINITY, most = 0;
    for (size_t i = 0; i < layers.sample_count; i++) {
        size_t texel = layers.samples[i];
        bool floor_texel = false;
        for (int n = 0; n < lit.charts.items[0].size[0] * lit.charts.items[0].size[1]; n++) {
            floor_texel = floor_texel || chart_texel(&lit.charts.items[0], n % lit.charts.items[0].size[0], n / lit.charts.items[0].size[0]) == texel;
        }
        const double paint = 0.25;
        Vec now = vec_scaled(texel_light(layers.parts[PART_LAMPS], texel), exposure), was = old[floor_texel ? 0 : 2].corner[0], stored, before;
        for (int k = 0; k < 3; k++) {
            stored.v[k] = look_encoded(fmin(1, now.v[k] * paint));
            before.v[k] = look_encoded(paint) * was.v[k];
        }
        double share = look_luma(now) / look_luma((Vec){{look_brings_back(was.v[0], paint), look_brings_back(was.v[1], paint), look_brings_back(was.v[2], paint)}});
        for (int k = 0; k < 3; k++) { /* one share for all three colours, so the hue stays */
            CHECK(near(now.v[k], share * look_brings_back(was.v[k], paint), 1e-9));
        }
        shown += layers.weights[i] * look_luma(stored);
        showed += layers.weights[i] * look_luma(before);
        least = fmin(least, share);
        most = fmax(most, share);
    }
    CHECK(near(shown / showed, 0.95, 0.01) && least < 0.9 * most); /* and the lamp still gives a shape */
    for (size_t i = 0; i < (size_t)3 * LIGHT_WIDTH * layers.height; i++) {
        CHECK(layers.parts[PART_SKY][i] == 0 && layers.parts[PART_BOUNCE][i] == 0 && layers.parts[PART_LAMPS][i] >= 0);
    }
}

static void what_lies_round_a_level_keeps_its_old_light(void)
{
    static const uint8_t grey[] = {128, 128, 128, 255};
    static const char *const stars[] = {"stars"};
    Scene scene = box_room();
    scene.materials[1] = scene_painted("stars", (Picture){1, 1, grey}, false);
    scene.material_count = 2;
    scene.faces.items[2].material = scene.faces.items[3].material = 1;
    LightProfile profile = keeping_profile();
    const OldLight *old = old_light(&scene);
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    light_keep(&lit, &layers, old, 2, stars, 1);
    const Chart *chart = &lit.charts.items[1];
    for (int i = 0; i < chart->size[0]; i++) {
        double light = layers.parts[PART_LAMPS][3 * chart_texel(chart, i, 3)];
        CHECK(near(2 * light, look_brings_back(0.7, scene.materials[1].albedo.v[0]), 1e-9));
    }
}

/* --- profiles --- */

static const char PROFILE[] =
    "{\"schema\": \"motech.light-profile/1\", \"level\": \"demo:walk\", \"scene\": {\"suns\": [{\"name\": \"key\", \"color\": [1, 0.5, 0.25], "
    "\"intensity\": 2, \"direction\": [0.6, -0.8, 0], \"angle\": 0.5}], \"sky\": {\"color\": [0.5, 0.5, 1], \"intensity\": 0.1, \"reach\": 3, "
    "\"contact\": 1}, \"ground\": {\"color\": [1, 0.5, 0.25], \"intensity\": 0.04}, \"shadow_tint\": {\"color\": [0.2, 0.2, 1], \"intensity\": 0}, "
    "\"rim\": {\"color\": [1, 0.9, 0.8], \"intensity\": 0.3, \"direction\": [0, -0.6, 0.8]}, \"points\": [], \"spots\": [{\"name\": \"wall\", "
    "\"at\": {\"list\": \"starts\", \"number\": 1, \"move\": [0.5, 3, -1]}, \"color\": [1, 0.8, 0.6], \"intensity\": 150, \"radius\": 0.2, "
    "\"range\": 12, \"shadow\": true, \"live\": false, \"direction\": [0, -1, 0], \"inner\": 25, \"outer\": 45}], \"glows\": []}, "
    "\"baked\": {\"texels_per_metre\": 2, \"rays\": 16, \"bounces\": 1}, \"look\": {\"style\": \"clean-directional\", "
    "\"floor\": {\"percentile\": 5, \"match\": 1}, \"ceiling\": 0.9, \"key_to_fill\": {\"least\": 1, \"most\": 1000}}}";

/* The profile above with a part of its text changed. */
static Json *profile_with(const char *old, const char *new)
{
    const char *at = strstr(PROFILE, old);
    NEED(at, "the test changes no %s", old);
    return json_read(bytes_text(text("%.*s%s%s", (int)(at - PROFILE), PROFILE, new, at + strlen(old))), "profile");
}

static Json *starts(void)
{
    Json *rows = json_list();
    json_push(rows, JSON_NEW({"position", json_floats((double[]){0, 0, 0}, 3)}));
    json_push(rows, JSON_NEW({"position", json_floats((double[]){10, 0, 5}, 3)}));
    return JSON_NEW({"starts", rows});
}

static void lights_stand_in_the_level(void)
{
    LightProfile profile = light_profile_read(profile_with("demo", "demo"), "demo:walk", starts());
    CHECK(profile.sun_count == 1 && profile.lamp_count == 1 && !profile.keeps && profile.rays == 16);
    CHECK(profile.suns[0].colour.v[0] == 2 && profile.suns[0].colour.v[2] == 0.5 && near(profile.sky.v[2], 0.1, 1e-12));
    const Lamp *lamp = &profile.lamps[0];
    CHECK(lamp->at.v[0] == 10.5 && lamp->at.v[1] == 3 && lamp->at.v[2] == 4 && lamp->spot && near(lamp->outer, sqrt(0.5), 1e-12));
    /* A level that the game imports itself has no lists. */
    Json *own = profile_with("\"list\": \"starts\", \"number\": 1", "\"list\": \"level\", \"number\": 0");
    profile = light_profile_read(own, "demo:walk", nullptr);
    CHECK(profile.lamps[0].at.v[0] == 0.5);
    REFUSED("from a list of its level", (void)light_profile_read(own, "demo:walk", starts()));
}

static void a_profile_that_breaks_a_rule_is_refused(void)
{
    static const struct {
        const char *old, *new, *says;
    } cases[] = {
        {"\"rays\": 16", "\"rays\": 15", "out of range"},
        {"\"glows\": []", "\"glows\": [], \"mood\": 1", "mood is not a known field"},
        {"profile/1", "profile/2", "not allowed"},
        {"demo:walk", "demo:run", "names demo:run"},
        {"\"name\": \"wall\"", "\"name\": \"key\"", "two lights have the name key"},
        {"[0.6, -0.8, 0]", "[0, -2, 0]", "length 2.0000"},
        {"[0, -0.6, 0.8]", "[0, 0, 0]", "rim: the direction"},
        {"[0.5, 0.5, 1]", "[1.2, 1, 1]", "sky: a colour"},
        {"[0.2, 0.2, 1]", "[0, 0, 0]", "shadow_tint: a colour"},
        {"\"range\": 12", "\"range\": 0.2", "radius is not below"},
        {"\"inner\": 25", "\"inner\": 45", "inner cone"},
        {"\"least\": 1,", "\"least\": 1000,", "least is not below most"},
        {"\"number\": 1", "\"number\": 2", "no number 2"},
        {"\"live\": false", "\"live\": true", "can not place a live lamp"},
    };
    for (size_t i = 0; i < COUNT(cases); i++) {
        REFUSED(cases[i].says, (void)light_profile_read(profile_with(cases[i].old, cases[i].new), "demo:walk", starts()));
    }
}

static void every_profile_of_the_program_keeps_the_rules(void)
{
    size_t count = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        const char *path = assets()->items[i].name;
        if (strncmp(path, "profiles/ragewars/", 18) != 0) {
            continue;
        }
        const char *name = text("ragewars:%.4s", path + 18);
        const Json *value = asset_json(path);
        LightProfile profile = light_profile_read(value, name, nullptr);
        CHECK(profile.keeps && profile.lamp_count && !profile.sun_count && profile.density == 4 && profile.rays == 128 && profile.bounces == 3);
        /* The game refuses a field that it does not know. */
        const Json *given = json_read(light_profile_write(value), name);
        CHECK(!json_find(json_get(given, "look"), "original") && json_equal(json_get(given, "scene"), json_get(value, "scene")));
        CHECK(json_find(json_get(value, "look"), "original"));
        count++;
    }
    CHECK(count == 36);
}

/* The game places no live lamp from a list of a level, and it stops at a map whose profile holds one. */
static void no_profile_of_an_imported_map_holds_a_live_lamp(void)
{
    size_t count = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        const char *path = assets()->items[i].name;
        if (strncmp(path, "overlays/", 9) != 0 || !strstr(path, "/light/")) {
            continue;
        }
        const Json *value = asset_json(path), *scene = json_get(value, "scene");
        schema_check(value, schema_load("motech.light-profile/1"), path);
        const Json *lists[] = {json_get(scene, "points"), json_get(scene, "spots")};
        for (size_t l = 0; l < COUNT(lists); l++) {
            for (size_t n = 0; n < lists[l]->count; n++) {
                const Json *lamp = lists[l]->items[n];
                CHECK(!json_get(lamp, "live")->truth && strcmp(json_get_text(json_get(lamp, "at"), "list"), "level") != 0);
            }
        }
        count++;
    }
    /* Each one that an index lists was looked at. */
    size_t listed = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        const char *path = assets()->items[i].name;
        if (strncmp(path, "overlays/", 9) != 0 || !strstr(path, "/overlay.json")) {
            continue;
        }
        const Json *files = json_get(asset_json(path), "files");
        for (size_t k = 0; k < files->count; k++) {
            listed += strstr(json_get_text(files->items[k], "to"), "/light-profile.json") != nullptr;
        }
    }
    CHECK(count >= 3 && count == listed);
}

/* --- the air and the files --- */

static void a_probe_sees_the_sky_above_and_the_level_below(void)
{
    Scene scene = made_scene();
    Part slab = made_sheet(0, 4, 0, 10, 2, 2);
    made_add(&scene, made_sheet(0, 10, 0, 10, 0, 0), 0);
    made_add(&scene, slab, 0);
    slab.turned = true;
    made_add(&scene, slab, 0);
    LightProfile profile = made_profile(1, 32, 1);
    profile.sky = (Vec){{0.2, 0.2, 0.4}};
    profile.ground = (Vec){{0.3, 0.2, 0.1}};
    made_lamp(&profile, "lamp", (Vec){{7, 4, 5}});
    Lit lit = lit_open(&scene, &profile);
    CHECK(lit_inside(&lit, (Vec){{5, -1, 5}}) && !lit_inside(&lit, (Vec){{5, 1, 5}})); /* below the floor a probe sees its back */
    CHECK(!lit_inside(&lit, (Vec){{2, 1, 5}})); /* the two sides of the slab lie in one place, and neither is the back of a wall */
    Layers layers = layers_bake(&lit);
    Air air = air_measure(&lit, &layers, 2);
    CHECK(air.count[0] == 5 && air.count[1] == 1 && air.count[2] == 5 && air.probe_count == 25 && air.valid == 25);
    const Probe *under = &air.probes[0], *open = &air.probes[4];
    CHECK(near(open->sky[2].v[0], 0.2, 1e-9) && open->sky[3].v[0] == 0 && under->sky[2].v[0] < open->sky[2].v[0]);
    CHECK(open->bounce[3].v[0] > open->bounce[2].v[0]);
}

static void a_large_level_has_no_more_probes_than_its_file_holds(void)
{
    Scene scene = made_scene();
    made_add(&scene, made_sheet(0, 200, 0, 200, 0, 0), 0);
    made_add(&scene, made_sheet(0, 4, 0, 4, 100, 100), 0);
    LightProfile profile = made_profile(0.25, 1, 0);
    Lit lit = lit_open(&scene, &profile);
    Layers layers = layers_bake(&lit);
    Air wide = air_measure(&lit, &layers, 5), air = air_measure(&lit, &layers, 2);
    CHECK(wide.step == 5 && wide.probe_count == (size_t)40 * 20 * 40);
    CHECK(air.step > 2 && air.step < 2.5 && air.probe_count <= MOST_PROBES && air.probe_count > MOST_PROBES / 2);
    CHECK(air.origin.v[0] == air.step / 2 && (double)air.count[1] * air.step >= 100);
}

static void a_baked_level_reads_back(void)
{
    LightLevel level = {.name = "demo:walk", .base = "levels/demo/walk", .texture = "textures/demo/walk", .scene = box_room(),
                        .profile = profile_with("\"list\": \"starts\", \"number\": 1, \"move\": [0.5, 3, -1]", "\"list\": \"level\", \"number\": 0, \"move\": [4, 3, 4]"),
                        .sources = JSON_NEW({"levels/demo/walk/level.glb", json_text(sha256_text(bytes_text("level")))})};
    level.old = old_light(&level.scene);
    PUSH(&level.pieces, (LightPiece){.prop = 4, .object = 7, .corners = 6});
    PUSH(&level.pieces, (LightPiece){.sector = 1, .object = 9, .variant = 2, .corners = 30, .turned = true});
    LightReport report;
    ZipFiles files = light_level_bake(&level, &report);
    static const char *const names[] = {"levels/demo/walk/light-profile.json", "levels/demo/walk/baked-light.bin", "levels/demo/walk/light-probes.bin",
                                        "textures/demo/walk_visibility.png", "textures/demo/walk_lamps.png", "textures/demo/walk_sky.png",
                                        "textures/demo/walk_bounce.png", "levels/demo/walk/baked-light.json"};
    CHECK(files.count == COUNT(names));
    for (size_t i = 0; i < files.count; i++) {
        CHECK(!strcmp(files.items[i].name, names[i]));
    }
    const Json *document = json_read(files.items[7].data, "baked_light");
    CHECK(!strcmp(json_get_text(document, "profile"), sha256_text(files.items[0].data)) && json_get_number(document, "exposure") == report.exposure);
    CHECK(!strcmp(json_get_text(json_get(json_get(document, "visibility"), "channels"), "key"), "r"));
    Bytes corners = files.items[1].data;
    CHECK(!memcmp(corners.data, "MTBL", 4) && le32(corners, 4) == 1 && le32(corners, 8) == 2 && le32(corners, 12) == 36);
    static const uint32_t rows[] = {0, 4, 7, 0, 0, 6, 1, 0, 9, 2, 6, 30};
    for (size_t i = 0; i < COUNT(rows); i++) {
        CHECK(le32(corners, 16 + 4 * i) == rows[i]);
    }
    /* A turned piece gets back the order of its model: the second and the third corner of each face change places. */
    Charts charts = charts_make(&level.scene.faces, 2);
    const Point *points = charts_corners(&charts);
    static const size_t order[] = {0, 1, 2, 3, 4, 5, 6, 8, 7, 9, 11, 10};
    for (size_t i = 0; i < COUNT(order); i++) {
        CHECK(near(le_float(corners, 64 + 8 * i), points[order[i]].u, 1e-7) && near(le_float(corners, 68 + 8 * i), points[order[i]].v, 1e-7));
    }
    CHECK(corners.size == 64 + 8 * 36);
    Bytes probes = files.items[2].data;
    CHECK(!memcmp(probes.data, "MTLP", 4) && le32(probes, 32) == 4 && le32(probes, 36) == 2 && le32(probes, 40) == 4);
    CHECK(probes.size == 52 + 37 * report.probes && report.probes == 32 && probes.data[52] == 1);
    LightProfile profile = light_profile_read(level.profile, level.name, nullptr);
    Lit lit = lit_open(&level.scene, &profile);
    Layers layers = layers_bake(&lit);
    Picture lamps = png_read(files.items[4].data);
    double scale = json_get_number(json_get(json_get(document, "parts"), "lamps"), "scale");
    CHECK(lamps.width == LIGHT_WIDTH && lamps.height == layers.height && files.items[4].data.size < LIGHT_WIDTH * layers.height);
    for (size_t i = 0; i < layers.sample_count; i++) {
        double stored = lamps.rgba[4 * layers.samples[i]] / 255.0, light = layers.parts[PART_LAMPS][3 * layers.samples[i]];
        CHECK(near(light, scale * stored * stored, 0.005 * scale));
    }
    level.pieces.items[1].corners = 27;
    REFUSED("the pieces hold 33 corners and the bake 36", (void)light_level_bake(&level, &report));
}

static void the_floor_of_the_old_light_is_measured_by_surface(void)
{
    Scene scene = box_room();
    OldLight *old = old_light(&scene);
    double blue = look_encoded(look_luma((Vec){{look_decoded(0.2), look_decoded(0.3), look_decoded(0.8)}}));
    double red = look_encoded(look_luma((Vec){{look_decoded(0.7), look_decoded(0.3), look_decoded(0.2)}}));
    CHECK(blue < red && near(light_level_floor(&scene, old, 5), blue, 1e-9) && near(light_level_floor(&scene, old, 40), red, 1e-9));
}

/* The level of a pack: the walkway of a made level, with the light of its rig. */
static void a_level_of_a_pack_gets_its_bake_from_an_overlay(void)
{
    static const double same[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    static const char head[] = "MTLM\1\0\0\0";
    Source source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Json *row = JSON_NEW({"overlay", json_text("made")}), *meshes = json_list(), *nodes = json_list(), *materials = json_list(), *primitives = json_list();
    Scene scene = box_room();
    Glb glb = glb_new();
    Doubles positions = {0}, normals = {0}, uvs = {0}, corners = {0};
    for (size_t i = 0; i < 9 * scene.faces.count; i++) {
        PUSH(&positions, scene.faces.items[i / 9].corner[i / 3 % 3].v[i % 3]);
        PUSH(&normals, scene.faces.items[i / 9].normal[i / 3 % 3].v[i % 3]);
    }
    for (size_t i = 0; i < 3 * scene.faces.count; i++) {
        PUSH(&uvs, 0);
        PUSH(&uvs, 0);
        PUSH(&corners, (double)i);
    }
    Json *attributes = JSON_NEW({"POSITION", glb_add(&glb, &positions, "VEC3", FORM_F32, GL_VERTICES)},
                                {"NORMAL", glb_add(&glb, &normals, "VEC3", FORM_F32, GL_VERTICES)},
                                {"TEXCOORD_0", glb_add(&glb, &uvs, "VEC2", FORM_F32, GL_VERTICES)});
    json_push(primitives, JSON_NEW({"attributes", attributes}, {"material", json_int(0)}, {"indices", glb_add(&glb, &corners, "SCALAR", FORM_U32, GL_INDICES)}));
    json_push(meshes, JSON_NEW({"primitives", primitives}));
    json_push(nodes, JSON_NEW({"name", json_text("cluster")}));
    json_push(nodes, JSON_NEW({"mesh", json_int(0)}, {"matrix", json_floats(same, 16)}));
    Json *surface = JSON_NEW({"baseColorFactor", json_floats((double[]){0.5, 0.5, 0.5, 1}, 4)});
    json_push(materials, JSON_NEW({"name", json_text("grey")}, {"pbrMetallicRoughness", surface}));
    pack_add_from(&pack, "levels/demo/walk/level.glb", glb_finish(&glb, JSON_NEW({"meshes", meshes}, {"nodes", nodes}, {"materials", materials})), row);
    /* Only the light is asked of these two, so they skip the check of a whole file. */
    PUSH(&pack, (PackFile){"levels/demo/walk/level.json", json_write(starts(), false), json_list()});
    PUSH(&pack, (PackFile){"levels/demo/walk/collision.bin", (Bytes){(const uint8_t *)head, sizeof head}, json_list()});
    Json *lights = json_list();
    json_push(lights, JSON_NEW({"type", json_text("directional")}, {"color", json_floats((double[]){1, 1, 1}, 3)}, {"intensity", json_int(1)},
                               {"shadow", json_bool(false)}, {"direction", json_floats((double[]){0, -1, 0}, 3)}));
    Json *rig = JSON_NEW({"ambient", json_floats((double[]){0.2, 0.2, 0.2}, 3)}, {"lights", lights});
    pack_add_from(&pack, "levels/demo/walk/lights.json",
                  json_write(JSON_NEW({"schema", json_text("motech.lights/1")}, {"authentic", rig}, {"dynamic", rig}), false), row);
    Overlay overlay = {.file = "light/walk.json", .to = "levels/demo/walk/light-profile.json", .base = "levels/demo/walk/level.glb", .row = row,
                       .data = json_write(profile_with("[0.5, 3, -1]", "[-6, 3, -1]"), false)};
    light_level_apply(&pack, &overlay);
    const Json *document = pack_json(&pack, "levels/demo/walk/baked-light.json"), *read = json_get(document, "source");
    CHECK(!strcmp(json_get_text(read, "levels/demo/walk/level.glb"), sha256_text(pack_bytes(&pack, "levels/demo/walk/level.glb"))));
    CHECK(json_find(read, "levels/demo/walk/lights.json") && json_find(read, "levels/demo/walk/level.json"));
    Bytes table = pack_bytes(&pack, "levels/demo/walk/baked-light.bin");
    CHECK(le32(table, 8) == 1 && le32(table, 16) == WHOLE_LEVEL && le32(table, 20) == 1 && le32(table, 36) == 36); /* the second node */
    CHECK(pack_find(&pack, "textures/demo/walk_lamps.png") && pack_find(&pack, "levels/demo/walk/light-probes.bin"));
}

TestList light_level_tests(void)
{
    static const Test tests[] = {
        {"dark_light_shows_as_it_is_and_bright_light_stays_below_the_ceiling", dark_light_shows_as_it_is_and_bright_light_stays_below_the_ceiling},
        {"the_dark_floor_is_measured_by_surface_and_not_by_count", the_dark_floor_is_measured_by_surface_and_not_by_count},
        {"key_to_fill_counts_the_surface_that_key_light_reaches", key_to_fill_counts_the_surface_that_key_light_reaches},
        {"a_beam_fades_and_a_dim_channel_shows_as_in_the_old_game", a_beam_fades_and_a_dim_channel_shows_as_in_the_old_game},
        {"a_brightness_is_bent_into_the_range_of_the_old_light", a_brightness_is_bent_into_the_range_of_the_old_light},
        {"a_room_without_a_lamp_gets_its_share", a_room_without_a_lamp_gets_its_share},
        {"the_lower_side_of_water_finds_its_upper_side", the_lower_side_of_water_finds_its_upper_side},
        {"a_level_keeps_the_hue_and_the_mean_of_its_old_light", a_level_keeps_the_hue_and_the_mean_of_its_old_light},
        {"what_lies_round_a_level_keeps_its_old_light", what_lies_round_a_level_keeps_its_old_light},
        {"lights_stand_in_the_level", lights_stand_in_the_level},
        {"a_profile_that_breaks_a_rule_is_refused", a_profile_that_breaks_a_rule_is_refused},
        {"every_profile_of_the_program_keeps_the_rules", every_profile_of_the_program_keeps_the_rules},
        {"no_profile_of_an_imported_map_holds_a_live_lamp", no_profile_of_an_imported_map_holds_a_live_lamp},
        {"a_probe_sees_the_sky_above_and_the_level_below", a_probe_sees_the_sky_above_and_the_level_below},
        {"a_large_level_has_no_more_probes_than_its_file_holds", a_large_level_has_no_more_probes_than_its_file_holds},
        {"a_baked_level_reads_back", a_baked_level_reads_back},
        {"the_floor_of_the_old_light_is_measured_by_surface", the_floor_of_the_old_light_is_measured_by_surface},
        {"a_level_of_a_pack_gets_its_bake_from_an_overlay", a_level_of_a_pack_gets_its_bake_from_an_overlay},
    };
    return (TestList){tests, COUNT(tests)};
}
