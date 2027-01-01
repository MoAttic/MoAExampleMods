/* The export of every figure and move: what counts as a figure, the numbers of a move in its bin, the weapons of a cast and how each game
 * keeps its joints. All bytes are made here. */
#include "core/figures/figures.h"
#include "core/files.h"
#include "test.h"

/* The headers of the games declare the same names, so no file may hold two of them. */
extern const FigureReader TUROK1_FIGURES, TUROK2_FIGURES, TUROK3_FIGURES;

enum { ROOT = 0x100, NODE_ROW = 112 };

static Bytes copy_of(const Buffer *buffer)
{
    uint8_t *out = mem(buffer->size, 1);
    memcpy(out, buffer->data, buffer->size);
    return (Bytes){out, buffer->size};
}

static Bytes no_set(void) { return made_set(nullptr, 0); }

/* A cartridge whose root set holds a bank of objects and one of pictures, which is empty. */
static Layout made_layout(Source *source, Bytes objects)
{
    Buffer image = {0};
    put_bytes(&image, made_cartridge(ROOT));
    put_bytes(&image, SET(objects, no_set()));
    put_zeros(&image, -image.size % 4); /* an image of a cartridge is whole words */
    *source = n64_source(copy_of(&image));
    return (Layout){.pack = "demo", .sha256 = source->sha256, .root = ROOT, .slots = {{"objects", 0}, {"pictures", 1}}};
}

static size_t two_variants(Bytes object)
{
    (void)object;
    return 2;
}

/* One triangle on the joint that the first byte of the second part of the object names. */
static Batches made_read(Bytes object, size_t variant, const Ints *grey)
{
    (void)variant;
    (void)grey;
    BytesList parts = members(object);
    Batch batch = {.skin = {.texture = NO_TEXTURE}, .corner_count = 3, .corners = mem(3, sizeof *batch.corners)};
    for (size_t i = 0; i < 3; i++) {
        batch.corners[i].joint = member(&parts, 1).data[0];
        batch.corners[i].position.v[i] = 1;
    }
    PUSH(&batch.faces, (Face){{0, 1, 2}});
    Batches out = {0};
    PUSH(&out, batch);
    return out;
}

static const ShapeReader MADE_SHAPES = {two_variants, made_read};

static size_t made_joints(Bytes object, const int **parents)
{
    static const int up[] = {-1, 0};
    (void)object;
    int *out = mem(2, sizeof *out);
    memcpy(out, up, sizeof up);
    *parents = out;
    return 2;
}

/* Two frames of one place, the second one a step further, with the turn of the root. */
static FigureMove made_move(Bytes data)
{
    Place *rest = mem(1, sizeof *rest);
    rest[0] = (Place){{{1, 2, 3}}, NO_TURN};
    FigureMove out = {.rest = rest, .joints = 1};
    for (int f = 0; f < 2; f++) {
        Place *pose = mem(1, sizeof *pose);
        pose[0] = (Place){{{(double)data.data[0] + f, 0, 0}}, NO_TURN};
        PUSH(&out.frames, pose);
    }
    int *turns = mem(2, sizeof *turns);
    turns[0] = -32768;
    turns[1] = 900;
    out.turns = turns;
    return out;
}

static const FigureCast MADE_CAST = {.object = 0, .characters = 1, .weapons = 1, .hand = 1};
static const FigureReader MADE = {made_joints, made_move, &MADE_SHAPES, &MADE_CAST};

/* A figure whose triangles hang on a joint, a figure without a move and an object of no bytes. */
static Bytes made_objects(const uint8_t *joint)
{
    static const uint8_t five = 5;
    Bytes figure = SET({0}, {joint, 1}, SET({&five, 1}, {0}));
    return SET(figure, SET({0}, {joint, 1}, no_set()), {0});
}

static Pack made_pack(Source *source, const Layout *layout)
{
    Pack pack = pack_new("demo", source, "demo", "1");
    shapes_export(&pack, layout, &MADE_SHAPES);
    return pack;
}

static void a_figure_lists_its_moves_and_weapons(void)
{
    static const uint8_t hand = 1;
    Source source;
    Layout layout = made_layout(&source, made_objects(&hand));
    Pack pack = made_pack(&source, &layout);
    figures_export(&pack, &layout, &MADE);

    const Json *report = pack_json(&pack, "data/demo/figures.json"), *rows = json_get(report, "rows");
    CHECK(json_get_int(report, "objects") == 3 && json_get_int(report, "figures") == 1 && json_get_int(report, "moves") == 1);
    CHECK(json_get_int(report, "empty") == 1 && json_get_int(report, "unread") == 0);
    const Json *figure = rows->items[0], *moves = json_get(figure, "moves"), *variants = json_get(figure, "variants");
    CHECK(json_get_int(figure, "joints") == 2 && json_get(figure, "parents")->count == 2);
    CHECK(moves->count == 2 && json_get(moves->items[1], "empty")->truth);
    CHECK(json_get_int(moves->items[0], "frames") == 2 && json_get_int(moves->items[0], "joints") == 1);
    CHECK(json_get_int(moves->items[0], "offset") == 0 && json_get_int(moves->items[0], "turn_offset") == 84);
    CHECK(!strcmp(json_get_text(variants->items[0], "kind"), "character") && !json_find(variants->items[0], "joint"));
    CHECK(!strcmp(json_get_text(variants->items[1], "kind"), "weapon") && json_get_int(variants->items[1], "joint") == 1);
    CHECK(!strcmp(json_get_text(variants->items[1], "shape"), "models/demo/shapes/0000_01.glb"));

    Bytes bin = pack_bytes(&pack, "data/demo/figures/0000.bin");
    CHECK(bin.size == 92);
    CHECK(le_float(bin, 0) == 1 && le_float(bin, 24) == 1);   /* the rest place */
    CHECK(le_float(bin, 28) == 5 && le_float(bin, 56) == 6); /* the frames */
    CHECK(le_float(bin, 84) == -32768 && le_float(bin, 88) == 900);
}

static size_t no_joints(Bytes object, const int **parents)
{
    (void)object;
    *parents = nullptr;
    return 0;
}

static void the_moves_of_an_object_without_joints_are_unread(void)
{
    static const uint8_t hand = 1;
    Source source;
    Layout layout = made_layout(&source, made_objects(&hand));
    Pack pack = made_pack(&source, &layout);
    const FigureReader reader = {no_joints, made_move, &MADE_SHAPES, nullptr};
    figures_export(&pack, &layout, &reader);
    const Json *report = pack_json(&pack, "data/demo/figures.json");
    CHECK(!json_get(report, "rows")->count && json_get_int(report, "moves") == 0);
    CHECK(json_get_int(report, "empty") == 1 && json_get_int(report, "unread") == 1);
}

static void what_does_not_fit_refuses_the_pack(void)
{
    static const uint8_t hand = 1, foot = 0;
    Source source;
    Layout layout = made_layout(&source, made_objects(&foot));
    Pack pack = made_pack(&source, &layout);
    REFUSED("not on the hand", figures_export(&pack, &layout, &MADE));

    layout = made_layout(&source, made_objects(&hand));
    Pack bare = pack_new("demo", &source, "demo", "1");
    REFUSED("need the shapes", figures_export(&bare, &layout, &MADE));

    static const FigureCast many = {.object = 0, .characters = 2, .weapons = 1, .hand = 1}, gone = {.object = 1, .hand = 1};
    FigureReader reader = MADE;
    reader.cast = &many;
    Pack other = made_pack(&source, &layout);
    REFUSED("holds 2 variants", figures_export(&other, &layout, &reader));
    reader.cast = &gone;
    Pack last = made_pack(&source, &layout);
    REFUSED("is no figure", figures_export(&last, &layout, &reader));
}

/* A clip of the first game with two frames, two rest places and no moving track. */
static Bytes first_game_clip(unsigned turn)
{
    Buffer turns = {0}, pairs = {0}, rest = {0}, none = {0};
    put_be32(&turns, 2);
    put_be32(&turns, 2);
    put_be16(&turns, 0);
    put_be16(&turns, turn);
    put_be32(&pairs, 4);
    put_be32(&pairs, 3);
    for (int i = 0; i < 3; i++) {
        put_be32(&pairs, 0xFFFFFFFF);
    }
    put_be32(&rest, 20);
    put_be32(&rest, 2);
    for (int i = 0; i < 2; i++) {
        put_be32(&rest, 0x40E00000); /* 7 */
        put_zeros(&rest, 14);
        put_be16(&rest, 32767);
    }
    put_be32(&none, 4);
    put_be32(&none, 0);
    return SET(copy_of(&turns), copy_of(&pairs), copy_of(&rest), copy_of(&none), copy_of(&none), {0}, {0});
}

static void a_first_game_move_keeps_the_turn_of_its_root(void)
{
    FigureMove move = TUROK1_FIGURES.move(first_game_clip(0xFFF6));
    CHECK(move.frames.count == 2 && move.joints == 2 && move.turns[0] == 0 && move.turns[1] == -10);
    CHECK(move.rest[1].at.v[0] == 7 && move.frames.items[1][1].at.v[0] == 7 && move.frames.items[1][1].turn.v[3] == 1);
}

/* A node of the second game holds its row in its second part. */
static Bytes second_game_node(unsigned parent)
{
    Buffer row = {0};
    put_zeros(&row, 100);
    put_u8(&row, parent);
    put_zeros(&row, NODE_ROW - 101);
    return SET({0}, copy_of(&row));
}

static void each_game_keeps_its_joints_its_own_way(void)
{
    const int *parents = nullptr;
    Bytes second = SET({0}, SET({0}, {0}, {0}, SET(second_game_node(0xFF), second_game_node(0))), {0});
    CHECK(TUROK2_FIGURES.joints(second, &parents) == 2 && parents[0] == -1 && parents[1] == 0);
    CHECK(TUROK2_FIGURES.joints(SET({0}, {0}, {0}), &parents) == 0);

    Buffer nodes = {0};
    put_be32(&nodes, NODE_ROW);
    put_be32(&nodes, 2);
    for (unsigned i = 0; i < 2; i++) {
        put_zeros(&nodes, 100);
        put_u8(&nodes, i ? 0 : 0xFF);
        put_zeros(&nodes, NODE_ROW - 101);
    }
    Bytes third = SET({0}, SET(SET({0}, {0}, {0}, {0}, copy_of(&nodes))), {0});
    CHECK(TUROK3_FIGURES.joints(third, &parents) == 2 && parents[0] == -1 && parents[1] == 0);
    CHECK(TUROK3_FIGURES.joints(SET({0}, {0}, {0}), &parents) == 0);

    Buffer links = {0}, leaf = {0};
    put_be32(&links, 4);
    put_be32(&links, 1);
    put_be32(&links, 1);
    put_be32(&leaf, 4);
    put_be32(&leaf, 0);
    Bytes root = SET(copy_of(&links), {0}, no_set()), child = SET(copy_of(&leaf), {0}, no_set());
    Bytes first = SET({0}, SET({0}, SET(root, child)), {0});
    CHECK(TUROK1_FIGURES.joints(first, &parents) == 2 && parents[0] == -1 && parents[1] == 0);
    CHECK(TUROK1_FIGURES.joints(SET({0}, {0}, {0}), &parents) == 0);
}

TestList figures_tests(void)
{
    static const Test tests[] = {
        {"a_figure_lists_its_moves_and_weapons", a_figure_lists_its_moves_and_weapons},
        {"the_moves_of_an_object_without_joints_are_unread", the_moves_of_an_object_without_joints_are_unread},
        {"what_does_not_fit_refuses_the_pack", what_does_not_fit_refuses_the_pack},
        {"a_first_game_move_keeps_the_turn_of_its_root", a_first_game_move_keeps_the_turn_of_its_root},
        {"each_game_keeps_its_joints_its_own_way", each_game_keeps_its_joints_its_own_way},
    };
    return (TestList){tests, COUNT(tests)};
}
