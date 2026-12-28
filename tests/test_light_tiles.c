/* The tracked form of baked light. MonkeyWars reads the same made file in packaging/native/tests/test_light_tiles.c, so a change of the form
 * shows on both sides. */
#include <math.h>

#include "core/light_look.h"
#include "core/light_tiles.h"
#include "core/sha256.h"
#include "made.h"
#include "test.h"

static const char SOURCE[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

/* A closed room of 8 by 4 by 8 metres with a lamp and a live lamp, a blue floor and a red rest. */
MadeTiles made_tiles(double quality)
{
    static const double w = 8, h = 4;
    MadeTiles out = {.scene = mem(1, sizeof *out.scene), .profile = mem(1, sizeof *out.profile), .lit = mem(1, sizeof *out.lit),
                     .layers = mem(1, sizeof *out.layers), .exposure = 1.7};
    *out.scene = made_scene();
    Part ceiling = made_sheet(0, w, 0, w, h, h);
    ceiling.turned = true;
    made_add(out.scene, made_sheet(0, w, 0, w, 0, 0), 0);
    made_add(out.scene, ceiling, 0);
    made_add(out.scene, (Part){{{{0, 0, 0}}, {{w, 0, 0}}, {{w, h, 0}}, {{0, h, 0}}}, false}, 0);
    made_add(out.scene, (Part){{{{w, 0, w}}, {{0, 0, w}}, {{0, h, w}}, {{w, h, w}}}, false}, 0);
    made_add(out.scene, (Part){{{{0, 0, w}}, {{0, 0, 0}}, {{0, h, 0}}, {{0, h, w}}}, false}, 0);
    made_add(out.scene, (Part){{{{w, 0, 0}}, {{w, 0, w}}, {{w, h, w}}, {{w, h, 0}}}, false}, 0);
    OldLight *old = mem(out.scene->faces.count, sizeof *old);
    for (size_t i = 0; i < 3 * out.scene->faces.count; i++) {
        old[i / 3].corner[i % 3] = i / 3 < 2 ? (Vec){{0.2, 0.3, 0.8}} : (Vec){{0.7, 0.3, 0.2}};
    }
    *out.profile = made_profile(2, 32, 2);
    made_lamp(out.profile, "lamp", (Vec){{2, 3, 2}});
    made_lamp(out.profile, "key", (Vec){{6, 2, 6}})->live = true;
    out.profile->sky = out.profile->ground = (Vec){{0.01, 0.01, 0.01}};
    out.profile->keeps = true;
    out.profile->keeping = (Keeping){.least = 0.2, .dark = 0.6, .most = 1.5, .mean = 0.95};
    *out.lit = lit_open(out.scene, out.profile);
    *out.layers = layers_bake(out.lit);
    light_keep(out.lit, out.layers, old, out.exposure, nullptr, 0);
    int channels[NAMED];
    layers_channels(out.layers, channels);
    Air air = air_measure(out.lit, out.layers, 4);
    const TilesInput input = {.lit = out.lit, .layers = out.layers, .old = old, .air = &air, .channels = channels, .source = SOURCE,
                              .exposure = out.exposure, .quality = quality};
    out.file = light_tiles_file(&input);
    out.layers->parts[PART_SKY][0] = 1;
    REFUSED("tiles have no place for it", (void)light_tiles_file(&input));
    out.layers->parts[PART_SKY][0] = 0;
    return out;
}

static void a_tile_file_names_its_level_and_its_lamps_and_no_size_of_a_wall(void)
{
    MadeTiles made = made_tiles(2);
    Bytes file = made.file;
    CHECK(!memcmp(file.data, "MTLT", 4) && le32(file, 4) == 1 && !memcmp(file.data + 8, SOURCE, 64));
    CHECK(le_float(file, 72) == 2 && fabs(le_float(file, 76) - made.exposure) < 1e-6 && le_float(file, 84) > 0 && le_float(file, 88) > 0);
    CHECK(file.data[240] == 1 && file.data[241] == 3 && !memcmp(file.data + 242, "key", 3) && file.data[245] == 0);
    CHECK(le32(file, 246) == file.size - 250);
    /* Even a room this small, in which the coder has little to learn from, takes less than a byte for the three colours of a texel. */
    size_t texels = 0;
    for (size_t i = 0; i < made.lit->charts.count; i++) {
        texels += chart_size(&made.lit->charts.items[i]);
    }
    CHECK(made.lit->charts.count == 6 && texels == 1368 && file.size - 250 < texels);
    CHECK(made_tiles(8).file.size < file.size);
}

static void the_same_level_gives_the_same_file(void)
{
    CHECK(same_bytes(made_tiles(2).file, made_tiles(2).file));
}

TestList light_tiles_tests(void)
{
    static const Test tests[] = {
        {"a_tile_file_names_its_level_and_its_lamps_and_no_size_of_a_wall", a_tile_file_names_its_level_and_its_lamps_and_no_size_of_a_wall},
        {"the_same_level_gives_the_same_file", the_same_level_gives_the_same_file},
    };
    return (TestList){tests, COUNT(tests)};
}
