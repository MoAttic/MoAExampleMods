/* The warps of a made cartridge, and the fog of a level with water. */
#include <math.h>

#include "core/files.h"
#include "core/light_rig.h"
#include "core/schema.h"
#include "games/turok2/turok2.h"
#include "test.h"

static Bytes made_table(size_t stride, const Buffer *rows)
{
    Buffer out = {0};
    put_be32(&out, (uint32_t)stride);
    put_be32(&out, (uint32_t)(rows->size / stride));
    put_bytes(&out, bytes_of(rows));
    return bytes_of(&out);
}

static void put_be_float(Buffer *out, float value)
{
    uint32_t word;
    memcpy(&word, &value, sizeof word);
    put_be32(out, word);
}

static void add_warp(Buffer *keys, Buffer *places, int key, Vec at, double yaw, unsigned level)
{
    put_be32(keys, (uint32_t)key);
    for (int k = 0; k < 3; k++) {
        put_be_float(places, (float)at.v[k]);
    }
    put_be_float(places, (float)yaw);
    put_be16(places, level);
    put_be16(places, 0);
}

/* The warps of the scene 7 lie in the levels 4 and 3. */
static Warps made_warps(void)
{
    Buffer keys = {0}, places = {0};
    add_warp(&keys, &places, 5, (Vec){{1, 2, 3}}, 0, 3);
    add_warp(&keys, &places, 7, (Vec){{9, 9, 9}}, 0, 4);
    add_warp(&keys, &places, 7, (Vec){{1000, 0, 1500}}, 0.5, 3);
    add_warp(&keys, &places, 7, (Vec){{2000, 0, 1500}}, 0, 3);
    Bytes cartridge = SET(SET(made_table(4, &keys), made_table(20, &places)));
    const Source source = {.data = cartridge, .sha256 = "made", .identity = JSON_NEW({"serial", json_text("made")})};
    const Layout layout = {.pack = "made", .sha256 = "made", .slots = {{"warps", 0}}};
    return warps_read(&layout, &source);
}

static void the_starts_of_a_scene_lie_in_one_level(void)
{
    Warps warps = made_warps();
    CHECK(warps.count == 4 && warps.items[2].at.v[2] == 1500 && warps.items[2].yaw == 0.5);
    CHECK(turok2_starts(&warps, 5, 3).count == 1);
    REFUSED("starts in level 4", (void)turok2_starts(&warps, 7, 3));
    REFUSED("names no scene 6", (void)turok2_starts(&warps, 6, 3));
}

static void add_sheet(Triangles *out, double x0, double x1, double z0, double z1, double y)
{
    const Vec a = {{x0, y, z0}}, b = {{x0, y, z1}}, c = {{x1, y, z1}}, d = {{x1, y, z0}};
    PUSH(out, (Triangle){{a, b, c}, 0});
    PUSH(out, (Triangle){{a, c, d}, 0});
}

/* The light of a level with water writes the fog under it, and a level whose light names none is refused. */
static void a_level_with_water_has_a_fog_under_it(void)
{
    static const char *const dynamic =
        "{\"schema\": \"modinstaller.light-dynamic/1\", \"ambient\": [0, 0, 0], \"sun\": {\"color\": [1, 1, 1], \"intensity\": 1, \"direction\": [0, -1, 0]}, "
        "\"fill\": {\"color\": [1, 1, 1], \"intensity\": 1, \"direction\": [0, -1, 0]}, \"lamps\": {\"color\": [1, 1, 1], \"intensity\": 1, \"range\": 9, "
        "\"shadow\": false, \"at\": []}, \"water\": {\"height\": 2, \"color\": [1, 1, 1], \"intensity\": 1, \"range\": 9}}";
    static const char *const fog = "{\"color\": [0, 0, 0], \"near\": 1, \"far\": 2}";
    for (int wet = 0; wet < 2; wet++) {
        for (int named = 0; named < 2; named++) {
            Source source = made_source();
            Pack pack = pack_new("demo", &source, "demo", "1");
            Triangles bed = {0};
            add_sheet(&bed, 0, 8, 0, 8, 0);
            const LevelFiles files = {.base = "levels/demo/yard", .collision = collision_write_triangles(&bed),
                                      .level = json_read(bytes_text(wet ? "{\"surfaces\": [{\"solid\": true, \"water_y\": 3}]}"
                                                                        : "{\"surfaces\": [{\"solid\": true}]}"), "level")};
            Json *air = JSON_NEW({"fog", json_read(bytes_text(fog), "fog")}, {"sampling", json_text("three-point")},
                                 {"sky", json_read(bytes_text("{\"top\": [0, 0, 0], \"horizon\": [0, 0, 0]}"), "sky")});
            if (named) {
                json_set(air, "underwater", json_read(bytes_text(fog), "fog"));
            }
            Json *still = authentic_rig(json_floats((double[]){0, 0, 0}, 3), json_floats((double[]){1, 1, 1}, 3), (Vec){{0, -1, 0}});
            Json *sources = json_list();
            json_push(sources, SOURCE_SPAN(&source, 0, 16, {"slot", 0}));
            if (wet && !named) {
                REFUSED("no underwater fog", (void)light_rig_add(&pack, &files, json_read(bytes_text(dynamic), "dynamic"), still, air, json_list()));
                continue;
            }
            (void)light_rig_add(&pack, &files, json_read(bytes_text(dynamic), "dynamic"), still, air, sources);
            const Json *written = pack_json(&pack, "levels/demo/yard/atmosphere.json");
            schema_check(written, schema_load("motech.atmosphere/1"), "atmosphere.json");
            CHECK((json_find(written, "underwater") != nullptr) == named);
        }
    }
}

TestList warps_tests(void)
{
    static const Test tests[] = {
        {"the_starts_of_a_scene_lie_in_one_level", the_starts_of_a_scene_lie_in_one_level},
        {"a_level_with_water_has_a_fog_under_it", a_level_with_water_has_a_fog_under_it},
    };
    return (TestList){tests, COUNT(tests)};
}
