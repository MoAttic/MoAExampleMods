/* The tracked form of a finished bake. MonkeyWars reads the same made file in packaging/native/tests/test_light_tiles.c, so a change of the form
 * shows on both sides. */
#include "core/light_code.h"
#include "core/light_tiles.h"
#include "core/sha256.h"
#include "made.h"
#include "test.h"

/* The made file, and the digests that the test of MonkeyWars names too. */
static const char TILES[] = "5f83780d40d9262ae1e77248a7b79fbc01b7c71a6c5069d1d2cf458c8d97ffee", 
                  AIR[] = "1656ff4765b37c568c859557a628ab08e227e152169d0d1b72da3740d9705b23";
static const int WALLS[3][2] = {{18, 12}, {5, 12}, {9, 2}};
static const TilesLamp SEEN[] = {{"key", 0}, {"far", 3}};
enum { TEXELS = 18 * 12 + 5 * 12 + 9 * 2, GRID_X = 5, GRID_Y = 3, GRID_Z = 4, PROBES = GRID_X * GRID_Y * GRID_Z };

/* Smooth colours with a hard edge, and a lamp that part of the wall sees. Texel 40 of the second build is another one. */
static uint8_t *made_texels(bool second)
{
    uint8_t *out = mem(TEXELS, TEXEL_BYTES);
    for (int i = 0; i < TEXELS; i++) {
        uint8_t *at = out + i * TEXEL_BYTES;
        int x = i % 18, y = i / 18 % 12;
        at[0] = (uint8_t)(40 + 9 * x + (i * 7 % 3));
        at[1] = (uint8_t)(x > 9 ? 255 : 30 + 5 * y);
        at[2] = (uint8_t)(at[0] / 2);
        at[3] = (uint8_t)(x < 6 ? 255 : x < 9 ? 90 * (9 - x) - 60 : 0);
        at[6] = (uint8_t)(i > 250);
    }
    if (second) {
        out[40 * TEXEL_BYTES + 1] ^= 0xFF;
        out[40 * TEXEL_BYTES + 6] = 9;
    }
    return out;
}

static Bytes made_air(bool second)
{
    Buffer out = {0};
    for (int i = 0; i < 6; i++) {
        put_f32(&out, i < 3 ? 1.5 * i : 2);
    }
    put_le32(&out, GRID_X);
    put_le32(&out, GRID_Y);
    put_le32(&out, GRID_Z);
    put_f32(&out, 0.25);
    put_f32(&out, second ? 0.75 : 0.5);
    for (int i = 0; i < PROBES; i++) {
        bool open = i % 7 != 3;
        put_u8(&out, open);
        for (int v = 1; v < PROBE_BYTES; v++) {
            put_u8(&out, open ? (unsigned)(i * 3 + v * 2 + (second && i > 50 && v == 4)) & 0xFFU : 0);
        }
    }
    return bytes_of(&out);
}

typedef struct {
    TilesBuild builds[2];
    TilesInput input;
} Made;

static Made *made_input(void)
{
    static const char digits[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    static const char others[] = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";
    Made *out = mem(1, sizeof *out);
    out->builds[0] = (TilesBuild){digits, 1.7, 0.6, made_texels(false), made_air(false)};
    out->builds[1] = (TilesBuild){others, 1.8, 0.7, made_texels(true), made_air(true)};
    out->input = (TilesInput){.density = 2, .ceiling = 0.9, .height = 14, .walls = WALLS, .wall_count = COUNT(WALLS), .lamps = SEEN,
                              .lamp_count = COUNT(SEEN), .builds = out->builds, .build_count = 2};
    return out;
}

static void the_made_files_are_the_ones_that_monkeywars_reads(void)
{
    Made *made = made_input();
    Bytes tiles = light_tiles_file(&made->input), air = light_air_file(&made->input);
    if (strcmp(sha256_text(tiles), TILES) != 0 || strcmp(sha256_text(air), AIR) != 0) {
        printf("the tiles of %zu bytes have %s and the air of %zu bytes %s\n", tiles.size, sha256_text(tiles), air.size, sha256_text(air));
    }
    CHECK(!strcmp(sha256_text(tiles), TILES) && !strcmp(sha256_text(air), AIR));
}

static void a_second_build_costs_only_what_differs(void)
{
    Made *made = made_input();
    Bytes both = light_tiles_file(&made->input), both_air = light_air_file(&made->input);
    made->input.build_count = 1;
    Bytes one = light_tiles_file(&made->input), one_air = light_air_file(&made->input);
    enum { HEAD = 64 + 8 + 8 + 4, HEAD_AIR = AIR_HEAD + 4 };
    CHECK(both.size > one.size + HEAD && both.size < one.size + HEAD + 40);
    CHECK(both_air.size > one_air.size + HEAD_AIR && both_air.size < one_air.size + HEAD_AIR + 40);
    CHECK(one.size < TEXELS * TEXEL_BYTES / 2);
}

static void what_the_files_cannot_hold_is_refused(void)
{
    Made *made = made_input();
    made->builds[1].source = "short";
    REFUSED("has no sha256", (void)light_tiles_file(&made->input));
    made = made_input();
    made->builds[1].air = cut(made->builds[1].air, 0, made->builds[1].air.size - PROBE_BYTES);
    REFUSED("another grid of air", (void)light_air_file(&made->input));
    made = made_input();
    made->input.lamps = (const TilesLamp[]){{"key", 0}, {"", 1}};
    REFUSED("does not fit the light file", (void)light_tiles_file(&made->input));
}

/* The order of the walls names the same wall first in whatever order the pieces stand. */
static void the_order_of_the_walls_does_not_hang_on_the_order_of_the_pieces(void)
{
    static const Part parts[] = {{{{{0, 0, 0}}, {{4, 0, 0}}, {{4, 4, 0}}, {{0, 4, 0}}}, false}, {{{{0, 0, 9}}, {{4, 0, 9}}, {{4, 4, 9}}, {{0, 4, 9}}}, false},
                                 {{{{0, 0, 9}}, {{4, 0, 9}}, {{4, 4, 9}}, {{0, 4, 9}}}, true}, {{{{0, 0, 3}}, {{8, 0, 3}}, {{8, 4, 3}}, {{0, 4, 3}}}, false}};
    static const int orders[2][COUNT(parts)] = {{0, 1, 2, 3}, {2, 3, 1, 0}};
    int found[2][COUNT(parts)];
    for (size_t n = 0; n < 2; n++) {
        Scene *scene = mem(1, sizeof *scene);
        *scene = made_scene();
        for (size_t i = 0; i < COUNT(parts); i++) {
            made_add(scene, parts[orders[n][i]], 0);
        }
        Charts charts = charts_make(&scene->faces, 2);
        size_t *order = light_tiles_order(&charts);
        CHECK(charts.count == COUNT(parts));
        for (size_t i = 0; i < COUNT(parts); i++) {
            found[n][i] = orders[n][scene->faces.items[charts.items[order[i]].members.items[0]].piece];
        }
    }
    CHECK(!memcmp(found[0], found[1], sizeof found[0]) && found[0][0] == 3);
}

TestList light_tiles_tests(void)
{
    static const Test tests[] = {
        {"the_made_files_are_the_ones_that_monkeywars_reads", the_made_files_are_the_ones_that_monkeywars_reads},
        {"a_second_build_costs_only_what_differs", a_second_build_costs_only_what_differs},
        {"what_the_files_cannot_hold_is_refused", what_the_files_cannot_hold_is_refused},
        {"the_order_of_the_walls_does_not_hang_on_the_order_of_the_pieces", the_order_of_the_walls_does_not_hang_on_the_order_of_the_pieces},
    };
    return (TestList){tests, COUNT(tests)};
}
