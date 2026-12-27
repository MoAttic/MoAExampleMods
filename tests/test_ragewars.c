/* The levels of Rage Wars, on a pack of the game built in code. */
#include <math.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/sha256.h"
#include "games/ragewars/ragewars.h"
#include "install/install.h"
#include "test.h"

static const char PICTURE[] = "textures/world/wall.png", FENCE[] = "textures/world/fence.png";
static const double FAR = 2.38418579e-05, SHARE = 2 * 4.65661287e-10, TINT = 2.37487257e-06;

static bool near(double a, double b, double by) { return fabs(a - b) <= by; }
static bool near_vec(Vec a, double x, double y, double z, double by) { return near(a.v[0], x, by) && near(a.v[1], y, by) && near(a.v[2], z, by); }

/* A pack directory with its parts at steps of eight bytes. */
static Bytes directory(const Bytes *parts, size_t count)
{
    Buffer head = {0}, body = {0};
    size_t at = (8 + 4 * count + 7) / 8 * 8;
    put_le32(&head, (uint32_t)count);
    for (size_t i = 0; i < count; i++) {
        put_le32(&head, (uint32_t)(at + body.size));
        put_bytes(&body, parts[i]);
        put_zeros(&body, -parts[i].size % 8);
    }
    put_le32(&head, (uint32_t)(at + body.size));
    put_zeros(&head, at - head.size);
    put_bytes(&head, bytes_of(&body));
    return bytes_of(&head);
}
#define DIRECTORY(...) directory((const Bytes[]){__VA_ARGS__}, sizeof((const Bytes[]){__VA_ARGS__}) / sizeof(Bytes))

/* The records of a part, one plane of bytes after the other. */
static Bytes planes(size_t size, const Bytes *records, size_t count)
{
    Buffer out = {0};
    put_le32(&out, (uint32_t)size);
    put_le32(&out, (uint32_t)count);
    for (size_t i = 0; i < size * count; i++) {
        put_u8(&out, records[i % count].data[i / count]);
    }
    return bytes_of(&out);
}

static Bytes packed(int x, int z, unsigned bits, int height, unsigned flags, double scale)
{
    static const uint8_t box[] = {0, 10, 0, 1, 0, 10};
    Buffer out = {0};
    put_le32(&out, 0);
    put_f32(&out, scale);
    put_le16(&out, 7);
    put_le16(&out, 0xFFFF);
    put_le16(&out, flags);
    put_le16(&out, 0);
    put_le16(&out, (unsigned)height);
    put(&out, box, sizeof box);
    put(&out, (uint8_t[]){(uint8_t)bits, (uint8_t)x, (uint8_t)z, 0}, 4);
    return bytes_of(&out);
}

static Bytes loose(Vec place, const int turn[static 4], unsigned actor, Vec scale)
{
    Buffer out = {0}, half = {0};
    put_le32(&out, 0);
    for (int k = 0; k < 6; k++) {
        put_f32(&out, k < 3 ? place.v[k] : scale.v[k - 3]);
    }
    put_f32(&half, -200);
    put_f32(&half, 200);
    for (size_t k = 0; k < 6; k++) {
        put(&out, half.data + (k < 3 ? 2 : 6), 2);
    }
    put_le16(&out, 7);
    put_le16(&out, 0xFFFF);
    put_le16(&out, actor);
    put_u8(&out, 0);
    for (int k = 0; k < 4; k++) {
        put_u8(&out, (uint8_t)turn[k]);
    }
    put_u8(&out, 0);
    return bytes_of(&out);
}
static const int STRAIGHT[4] = {0, 0, 0, 127};
static const Vec WHOLE = {{1, 1, 1}}, ORIGIN = {{0, 0, 0}};

typedef struct {
    double wide, falloff, least;
    Vec at, colour;
    unsigned shape, darkens, chosen;
} Glowing;

static Bytes volume(Glowing light)
{
    Buffer out = {0};
    for (int k = 0; k < 3; k++) {
        put_le32(&out, (uint32_t)(int32_t)lround(light.at.v[k] / FAR));
    }
    put_zeros(&out, 12);
    for (int k = 0; k < 3; k++) {
        put_le32(&out, (uint32_t)lround(light.wide / FAR));
    }
    put_le32(&out, (uint32_t)lround(light.falloff / SHARE));
    put_le32(&out, (uint32_t)lround(light.least / SHARE));
    put_le32(&out, light.shape);
    put_le32(&out, 0);
    put_le32(&out, light.darkens);
    put_le32(&out, 0);
    for (int k = 0; k < 3; k++) {
        put_le32(&out, (uint32_t)lround(light.colour.v[k] / TINT));
    }
    put_le32(&out, light.chosen);
    return bytes_of(&out);
}

/* A light of 100, 50 and 0 that reaches 100 units and fades from its middle. */
static Glowing ball(void) { return (Glowing){.wide = 100, .falloff = 1, .least = 1, .colour = {{100, 50, 0}}}; }

static Bytes sector(const Bytes *near_ones, size_t near_count, const Bytes *free_ones, size_t free_count, const Bytes *lamps, size_t lamp_count, Bytes members)
{
    return DIRECTORY(planes(28, near_ones, near_count), planes(52, free_ones, free_count), planes(32, nullptr, 0), planes(76, lamps, lamp_count), members);
}

static RageSector *read_one(Bytes data)
{
    size_t count;
    Buffer info = {0};
    put_f32(&info, 100);
    RageSector *out = rage_sectors(bytes_of(&info), DIRECTORY(data), &count);
    CHECK(count == 1);
    return out;
}

/* A floor of one face, z up, that turns counter clockwise seen from above, and a vertex that no face uses. */
static Bytes thing(bool lit, bool painted)
{
    static const double places[] = {0, 0, 0, 100, 0, 0, 0, 100, 0, 9, 9, 9}, uvs[] = {0, 0, 1, 0, 0, 1, 0, 0};
    Glb glb = glb_new();
    Doubles position = {0}, normal = {0}, uv = {0}, colour = {0}, baked = {0}, corners = {0};
    for (size_t i = 0; i < 12; i++) {
        PUSH(&position, places[i]);
        PUSH(&normal, lit && i % 3 == 2);
    }
    for (size_t i = 0; i < 8; i++) {
        PUSH(&uv, uvs[i]);
    }
    for (size_t i = 0; i < 16; i++) {
        PUSH(&colour, painted ? (double[]){200, 100, 50, 255}[i % 4] : 255);
        PUSH(&baked, i % 4 == 3 ? lit : 10 * (double)(i % 4 + 1));
    }
    for (size_t i = 0; i < 3; i++) {
        PUSH(&corners, (double)i);
    }
    Json *attributes = JSON_NEW({"POSITION", glb_add(&glb, &position, "VEC3", FORM_F32, GL_VERTICES)},
                                {"NORMAL", glb_add(&glb, &normal, "VEC3", FORM_F32, GL_VERTICES)},
                                {"TEXCOORD_0", glb_add(&glb, &uv, "VEC2", FORM_F32, GL_VERTICES)},
                                {"COLOR_0", glb_add(&glb, &colour, "VEC4", FORM_U8, GL_VERTICES)},
                                {"_BAKED_LIGHT", glb_add(&glb, &baked, "VEC4", FORM_F32, GL_VERTICES)});
    Json *primitives = json_list(), *meshes = json_list(), *materials = json_list(), *samplers = json_list();
    json_push(primitives, JSON_NEW({"attributes", attributes}, {"material", json_int(0)}, {"indices", glb_add(&glb, &corners, "SCALAR", FORM_U16, GL_INDICES)}));
    json_push(meshes, JSON_NEW({"primitives", primitives}));
    json_push(materials, JSON_NEW({"extras", JSON_NEW({"variations", json_texts((const char *[]){PICTURE, FENCE}, 2)})}));
    json_push(samplers, JSON_NEW({"wrapS", json_int(33648)}));
    return glb_finish(&glb, JSON_NEW({"meshes", meshes}, {"materials", materials}, {"samplers", samplers}));
}

static Bytes actor(int variant, int variation)
{
    uint8_t *out = mem(40, 1);
    out[14] = (uint8_t)variant;
    out[18] = (uint8_t)variation;
    return (Bytes){out, 40};
}

/* The archive of a game with one level. */
static Bytes game(const Bytes *sectors, size_t count, int number, bool painted)
{
    static const uint8_t solid[] = {255, 0, 0, 255}, holes[] = {255, 0, 0, 255, 0, 0, 0, 0};
    Buffer info = {0};
    put_f32(&info, 100);
    put_zeros(&info, 13);
    put(&info, (uint8_t[]){0, 127, 0, 0, 0, 0, 0}, 7);
    ZipFiles files = {0};
    PUSH(&files, (ZipFile){text("levels/%04d/level_info.bin", number), bytes_of(&info)});
    PUSH(&files, (ZipFile){text("levels/%04d/scene_index.bin", number), directory(sectors, count)});
    PUSH(&files, (ZipFile){"data/world/scene_geometry.bin", DIRECTORY(actor(0, 0), actor(-1, 0), actor(0, 1), actor(2, 0))});
    PUSH(&files, (ZipFile){"models/0007.glb", thing(true, painted)});
    PUSH(&files, (ZipFile){"models/0007_02.glb", thing(false, painted)});
    PUSH(&files, (ZipFile){PICTURE, png_write(1, 1, solid)});
    PUSH(&files, (ZipFile){FENCE, png_write_small(2, 1, holes)});
    return zip_write(&files);
}

static RageLevel join_one(Bytes data)
{
    GamePack pack = game_open(game(&data, 1, 3, false));
    return rage_level(&pack, 3);
}

/* --- where the pieces stand --- */

static void a_packed_piece_stands_on_the_grid(void)
{
    const Bytes records[] = {packed(3, 2, 0x11, 10, 0, 2)};
    const RagePiece *piece = &read_one(sector(records, 1, nullptr, 0, nullptr, 0, (Bytes){0}))->pieces[0];
    CHECK(near_vec(matrix_apply(&piece->matrix, (Vec){{1, 0, 0}}), -300, 51.2, 198, 1e-4)); /* a quarter turn takes the x of the piece to -z */
    CHECK(near(matrix_apply(&piece->matrix, (Vec){{0, 0, 1}}).v[1], 53.2, 1e-4));             /* its z is up */
    CHECK(near(piece->low.v[0], -300.5, 1e-9) && near(piece->high.v[0], -300 + 102.4 + 0.5, 1e-4) && piece->object == 7);
}

static void a_free_piece_turns_and_scales(void)
{
    const Bytes records[] = {loose((Vec){{5, 6, 7}}, (int[]){0, 90, 0, 90}, 0, (Vec){{1, 2, 3}})};
    const RagePiece *piece = &read_one(sector(nullptr, 0, records, 1, nullptr, 0, (Bytes){0}))->pieces[0];
    CHECK(near_vec(matrix_apply(&piece->matrix, (Vec){{1, 0, 0}}), 5, 6, 6, 1e-9));
    CHECK(near_vec(matrix_apply(&piece->matrix, (Vec){{0, 1, 0}}), 8, 6, 7, 1e-9));
    CHECK(near_vec(matrix_apply(&piece->matrix, (Vec){{0, 0, 1}}), 5, 8, 7, 1e-9));
    CHECK(near_vec(piece->low, -195.5, -194.5, -193.5, 0) && near_vec(piece->high, 205.5, 206.5, 207.5, 0));
}

static void the_first_volume_has_the_last_list(void)
{
    static const uint8_t one[] = {0, 1, 0x07, 0xD1}, two[] = {0, 2, 0, 0, 0x0F, 0xA2}; /* 2001, then 0 and 4002 */
    Glowing chosen = ball();
    chosen.chosen = 1;
    const Bytes lamps[] = {volume(chosen), volume(ball())};
    const RageSector *found = read_one(sector(nullptr, 0, nullptr, 0, lamps, 2, DIRECTORY({one, sizeof one}, {two, sizeof two})));
    const RageVolume *first = &found->volumes[0];
    CHECK(found->volume_count == 2 && first->chosen && !found->volumes[1].chosen);
    CHECK(first->members.count == 2 && first->members.items[0] == 0 && first->members.items[1] == 2);
}

static void broken_parts_are_refused(void)
{
    Glowing flat = ball();
    flat.wide = 0;
    const Bytes lamps[] = {volume(flat)};
    CHECK(!read_one(sector(nullptr, 0, nullptr, 0, lamps, 1, (Bytes){0}))->volume_count); /* a flat volume lights nothing */
    CHECK(!read_one(directory(nullptr, 0))->piece_count);                                  /* a sector without parts is empty */
    REFUSED("has 1 parts and not 5", (void)read_one(DIRECTORY({0})));
    REFUSED("has no count", (void)rage_directory((Bytes){0}));
    REFUSED("does not hold 9 parts", (void)rage_directory((Bytes){(const uint8_t *)"\t\0\0\0", 4}));
    REFUSED("do not follow each other", (void)rage_directory((Bytes){(const uint8_t *)"\1\0\0\0\x0C\0\0\0\x63\0\0\0", 12}));
    const Bytes records[] = {packed(0, 0, 0, 0, 0, 1)};
    Bytes wrong = DIRECTORY(planes(27, records, 1), planes(52, nullptr, 0), planes(32, nullptr, 0), planes(76, nullptr, 0), {0});
    REFUSED("records of 28 bytes, it says 27", (void)read_one(wrong));
}

/* --- the light of the vertices --- */

static double reach_of(Glowing light, Vec place, Vec normal)
{
    const Bytes lamps[] = {volume(light)};
    return rage_reaches(&read_one(sector(nullptr, 0, nullptr, 0, lamps, 1, (Bytes){0}))->volumes[0], place, normal);
}

static void a_volume_fades_and_turns_away(void)
{
    static const Vec up = {{0, 127, 0}}, down = {{0, -127, 0}};
    Glowing light = ball();
    light.least = 0;
    CHECK(near(reach_of(light, (Vec){{0, -25, 0}}, up), 0.5, 1e-6) && reach_of(light, (Vec){{0, -25, 0}}, down) == 0);
    CHECK(reach_of(light, (Vec){{0, -101, 0}}, up) == 0 && reach_of(light, (Vec){{70, 70, 70}}, up) == 0);
    light.shape = VOLUME_CONE; /* it shines along its x */
    light.least = 1;
    CHECK(near(reach_of(light, (Vec){{50, 0, 0}}, up), 1, 1e-6) && near(reach_of(light, (Vec){{50, 25, 0}}, up), 0.5, 1e-6));
    CHECK(reach_of(light, (Vec){{-50, 0, 0}}, up) == 0);
    light.shape = VOLUME_BLOCK; /* it shines down */
    light.least = 0;
    light.falloff = 0.5;
    CHECK(near(reach_of(light, (Vec){{10, 40, 0}}, up), 1, 1e-6) && near(reach_of(light, (Vec){{75, 0, 0}}, up), 0.5, 1e-6));
    CHECK(reach_of(light, (Vec){0}, down) == 0);
}

static void a_colour_stays_in_its_span_and_a_volume_can_darken(void)
{
    static const Vec up = {{0, 127, 0}};
    Glowing dark = ball();
    dark.darkens = 1;
    const Bytes lamps[] = {volume(dark)};
    RageLights none = {0}, lights = {.items = {&read_one(sector(nullptr, 0, nullptr, 0, lamps, 1, (Bytes){0}))->volumes[0]}, .count = 1};
    CHECK(near_vec(rage_shade((Vec){{200, 200, 200}}, (Vec){0}, up, &lights), 100, 150, 200, 1));
    CHECK(near_vec(rage_shade((Vec){{-90, 3, 999}}, (Vec){0}, up, &none), 5, 5, 255, 0));
}

/* --- the joined level --- */

static void the_level_stands_in_metres_with_its_front_up(void)
{
    Glowing wide = ball();
    wide.wide = 1000;
    const Bytes near_ones[] = {packed(1, 2, 0, 0, 0, 1)}, free_ones[] = {loose(ORIGIN, STRAIGHT, 0, WHOLE)}, lamps[] = {volume(wide)};
    RageLevel level = join_one(sector(near_ones, 1, free_ones, 1, lamps, 1, (Bytes){0}));
    CHECK(level.pieces.count == 2 && level.scene.faces.count == 2 && level.scene.material_count == 1);
    const SceneFace *face = &level.scene.faces.items[0];
    CHECK(near_vec(face->corner[0], 2, 0, 4, 1e-5) && near_vec(face->normal[0], 0, 1, 0, 1e-7));
    CHECK(vec_cross(vec_minus(face->corner[1], face->corner[0]), vec_minus(face->corner[2], face->corner[0])).v[1] > 0);
    CHECK(level.scene.materials[0].mirror && !level.scene.materials[0].cutout && face->piece == 0 && level.scene.faces.items[1].piece == 1);
}

static void two_pieces_of_one_object_keep_their_own_light(void)
{
    Glowing small = ball();
    small.wide = 50;
    small.colour = (Vec){{100.5, 50.5, 0}};
    const Bytes near_ones[] = {packed(9, 9, 0, 0, 0, 1)}, free_ones[] = {loose(ORIGIN, STRAIGHT, 0, WHOLE)}, lamps[] = {volume(small)};
    RageLevel level = join_one(sector(near_ones, 1, free_ones, 1, lamps, 1, (Bytes){0}));
    CHECK(near_vec(vec_scaled(level.old[0].corner[0], 255), 10, 20, 30, 1e-9) && near_vec(vec_scaled(level.old[1].corner[0], 255), 110, 70, 30, 1e-9));
    /* A volume that is chosen for one piece leaves the other one dark. */
    static const uint8_t second[] = {0, 1, 0x07, 0xD1};
    small.wide = 1000;
    small.chosen = 1;
    const Bytes both[] = {packed(0, 0, 0, 0, 0, 1)}, chosen[] = {volume(small)};
    level = join_one(sector(both, 1, free_ones, 1, chosen, 1, DIRECTORY({second, sizeof second})));
    CHECK(near_vec(vec_scaled(level.old[0].corner[0], 255), 10, 20, 30, 1e-9) && level.old[1].corner[0].v[0] > 0.39);
    /* A level without volumes has its sun. */
    level = join_one(sector(both, 1, nullptr, 0, nullptr, 0, (Bytes){0}));
    CHECK(near_vec(level.old[0].corner[0], 1, 1, 1, 0));
}

static void a_piece_is_named_as_the_game_numbers_it(void)
{
    const Bytes near_ones[] = {packed(0, 0, 0, 0, 0x40, 1), packed(1, 1, 0, 0, 0, 1)};
    const Bytes free_ones[] = {loose(ORIGIN, STRAIGHT, 3, WHOLE), loose((Vec){{9, 0, 0}}, STRAIGHT, 0, (Vec){{-1, 1, 1}}), loose(ORIGIN, STRAIGHT, 1, WHOLE),
                               loose(ORIGIN, STRAIGHT, 2, WHOLE)};
    const Bytes sectors[] = {sector(nullptr, 0, nullptr, 0, nullptr, 0, (Bytes){0}), sector(near_ones, 2, free_ones, 4, nullptr, 0, (Bytes){0})};
    GamePack pack = game_open(game(sectors, 2, 3, false));
    RageLevel level = rage_level(&pack, 3);
    static const LightPiece wanted[] = {{1, 1, 7, 0, 3, true}, {1, 2, 7, 2, 3, true}, {1, 3, 7, 0, 3, false}, {1, 5, 7, 0, 3, true}};
    CHECK(level.pieces.count == COUNT(wanted)); /* the hidden one and the one that draws nothing stay out */
    for (size_t i = 0; i < level.pieces.count; i++) {
        const LightPiece *piece = &level.pieces.items[i];
        CHECK(piece->sector == wanted[i].sector && piece->prop == wanted[i].prop && piece->object == 7 && piece->variant == wanted[i].variant);
        CHECK(piece->corners == 3 && piece->turned == wanted[i].turned);
    }
    CHECK(level.scene.material_count == 2 && level.scene.materials[1].cutout && !strcmp(level.scene.materials[1].image, FENCE));
    CHECK(json_find(pack.read, "models/0007_02.glb") && json_find(pack.read, "levels/0003/scene_index.bin"));
    REFUSED("draws no still piece", (void)join_one(sector(near_ones, 1, nullptr, 0, nullptr, 0, (Bytes){0})));
    REFUSED("holds no levels/0004/level_info.bin", (void)rage_level(&pack, 4));
    pack = game_open(game(sectors, 2, 3, true));
    REFUSED("does not read paint", (void)rage_level(&pack, 3));
}

static void a_piece_with_a_mirrored_scale_keeps_its_front(void)
{
    static const Vec scales[] = {{{1, 1, 1}}, {{-1, 1, 1}}, {{2, 1, 0.5}}};
    for (size_t i = 0; i < COUNT(scales); i++) {
        const Bytes records[] = {loose(ORIGIN, STRAIGHT, 0, scales[i])};
        const SceneFace face = join_one(sector(nullptr, 0, records, 1, nullptr, 0, (Bytes){0})).scene.faces.items[0];
        Vec front = vec_cross(vec_minus(face.corner[1], face.corner[0]), vec_minus(face.corner[2], face.corner[0]));
        CHECK(vec_dot(front, face.normal[0]) > 0 && near_vec(face.normal[0], 0, 1, 0, 1e-6));
    }
}

static void neighbours_that_miss_the_grid_meet_on_it(void)
{
    const Bytes records[] = {loose(ORIGIN, STRAIGHT, 0, WHOLE), loose((Vec){{51.2, 0, 0}}, (int[]){0, 127, 0, 0}, 0, WHOLE)};
    const RagePiece *pieces = read_one(sector(nullptr, 0, records, 2, nullptr, 0, (Bytes){0}))->pieces;
    double west = rage_weld(&pieces[0].matrix, (Vec){{25.41, 7, 0}}).v[0], east = rage_weld(&pieces[1].matrix, (Vec){{25.78, 7, 0}}).v[0];
    CHECK(near(west, east, 1e-9) && near(west, 25.6, 1e-9) && rage_weld(&pieces[0].matrix, (Vec){{12, 0, 0}}).v[0] == 12);
}

/* Two walls that share the edge at 0, 0. The second one runs on to x and y. Answers the normals of the edge on both. */
static void bend(double x, double y, Vec out[static 2])
{
    RageVertex corners[] = {{.place = {{-1, 0, 0}}}, {.place = {{0, 0, 0}}}, {.place = {{0, 0, 1}}}, {.place = {{x, y, 0}}}};
    int faces[][3] = {{0, 1, 2}, {1, 3, 2}};
    RagePart part = {.vertices = corners, .vertex_count = 4, .faces = faces, .face_count = 2}, made = rage_creased(&part);
    for (size_t i = 0; i < 6; i++) {
        Vec now = made.vertices[made.faces[i / 3][i % 3]].place, before = corners[faces[i / 3][i % 3]].place;
        CHECK(near_vec(now, before.v[0], before.v[1], before.v[2], 0));
    }
    out[0] = unit_vec(made.vertices[made.faces[0][1]].normal);
    out[1] = unit_vec(made.vertices[made.faces[1][0]].normal);
}

static void the_corner_of_a_pillar_is_hard_and_a_gentle_bend_is_smooth(void)
{
    Vec normals[2];
    bend(0, 1, normals);
    CHECK(near_vec(normals[0], 0, -1, 0, 1e-9) && near_vec(normals[1], 1, 0, 0, 1e-9));
    bend(0.9, 0.436, normals);
    CHECK(vec_length(vec_minus(normals[0], normals[1])) < 1e-9 && normals[0].v[0] > 0 && normals[0].v[1] < 0);
}

/* --- the pack --- */

static char lines[2048];
static void note(const char *line) { strncat(lines, line, sizeof lines - strlen(lines) - 1); }

static void a_game_without_the_levels_of_the_profiles_is_refused(void)
{
    const Bytes records[] = {packed(0, 0, 0, 0, 0, 1)}, one = sector(records, 1, nullptr, 0, nullptr, 0, (Bytes){0});
    char folder[] = "/tmp/modinstaller-test-XXXXXX";
    NEED(mkdtemp(folder), "no folder for the test");
    lines[0] = '\0';
    REFUSED("Start the game once", (void)light_install(folder, note));
    const char *games = text("%s/games", folder), *own = text("%s/ragewars", games), *path = text("%s/us-rev1.pk3", own);
    NEED(!mkdir(games, 0777) && !mkdir(own, 0777), "no folder for the pack");
    REFUSED("us-rev1.pk3", (void)light_install(folder, note));
    Bytes archive = game(&one, 1, 3, false);
    FILE *file = fopen(path, "wb");
    NEED(file && fwrite(archive.data, 1, archive.size, file) == archive.size && !fclose(file), "the test pack cannot be written");
    REFUSED("holds no levels/0000/level_info.bin", (void)light_install(folder, note));
    CHECK(!lines[0]);
    (void)remove(path);
    CHECK(!rmdir(own)); /* empty, so the refused bake wrote nothing */
    rmdir(games);
    rmdir(folder);
}

static void memory_since_a_mark_goes_and_the_kept_bytes_stay(void)
{
    const char *before = text("before");
    MemMark mark = mem_mark();
    Bytes kept = {0};
    for (int i = 0; i < 100; i++) {
        kept = bytes_text(text("made %d", i));
    }
    kept = mem_free_but(mark, kept);
    CHECK(same_bytes(kept, bytes_text("made 99")) && !strcmp(before, "before"));
    kept = mem_free_but(mem_mark(), (Bytes){0});
    CHECK(!kept.size);
}

TestList ragewars_tests(void)
{
    static const Test tests[] = {
        {"a_packed_piece_stands_on_the_grid", a_packed_piece_stands_on_the_grid},
        {"a_free_piece_turns_and_scales", a_free_piece_turns_and_scales},
        {"the_first_volume_has_the_last_list", the_first_volume_has_the_last_list},
        {"broken_parts_are_refused", broken_parts_are_refused},
        {"a_volume_fades_and_turns_away", a_volume_fades_and_turns_away},
        {"a_colour_stays_in_its_span_and_a_volume_can_darken", a_colour_stays_in_its_span_and_a_volume_can_darken},
        {"the_level_stands_in_metres_with_its_front_up", the_level_stands_in_metres_with_its_front_up},
        {"two_pieces_of_one_object_keep_their_own_light", two_pieces_of_one_object_keep_their_own_light},
        {"a_piece_is_named_as_the_game_numbers_it", a_piece_is_named_as_the_game_numbers_it},
        {"a_piece_with_a_mirrored_scale_keeps_its_front", a_piece_with_a_mirrored_scale_keeps_its_front},
        {"neighbours_that_miss_the_grid_meet_on_it", neighbours_that_miss_the_grid_meet_on_it},
        {"the_corner_of_a_pillar_is_hard_and_a_gentle_bend_is_smooth", the_corner_of_a_pillar_is_hard_and_a_gentle_bend_is_smooth},
        {"a_game_without_the_levels_of_the_profiles_is_refused", a_game_without_the_levels_of_the_profiles_is_refused},
        {"memory_since_a_mark_goes_and_the_kept_bytes_stay", memory_since_a_mark_goes_and_the_kept_bytes_stay},
    };
    return (TestList){tests, COUNT(tests)};
}
