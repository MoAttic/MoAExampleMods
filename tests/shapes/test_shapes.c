/* The export of every picture and shape: each number of a bank is a file or stands as empty, and each game keeps its objects its own way.
 * All bytes are made here. */
#include "core/files.h"
#include "core/shapes/shapes.h"
#include "test.h"

/* The headers of the games declare the same names, so no file may hold two of them. */
extern const ShapeReader TUROK1_SHAPES, TUROK2_SHAPES, TUROK3_SHAPES;

enum { ROOT = 0x100, KEEPS_COLOUR = 0x80 };

static Bytes no_set(void) { return made_set(nullptr, 0); }

static Bytes copy_of(const Buffer *buffer)
{
    uint8_t *out = mem(buffer->size, 1);
    memcpy(out, buffer->data, buffer->size);
    return (Bytes){out, buffer->size};
}

static Bytes words(const uint16_t *values, size_t count)
{
    Buffer out = {0};
    for (size_t i = 0; i < count; i++) {
        put_be16(&out, values[i]);
    }
    return copy_of(&out);
}

#define WORDS(...) words((const uint16_t[]){__VA_ARGS__}, sizeof((const uint16_t[]){__VA_ARGS__}) / sizeof(uint16_t))

/* A picture of 2 by 2 texels, with 16 bits a texel. */
static Bytes colour_picture(void)
{
    static const uint8_t head[] = {4, 0, 1, 1};
    return SET({head, sizeof head}, SET(WORDS(0xF801, 0x07C1, 0x003F, 0x0000)), no_set());
}

/* A grey one with 4 bits a texel, two frames and one palette. It names no time for them. */
static Bytes grey_picture(void)
{
    static const uint8_t head[] = {3, 0, 1, 1}, first[] = {0x01, 0x01}, second[] = {0x10, 0x10};
    Buffer palette = {0};
    put_be16(&palette, 0x40FF);
    put_be16(&palette, 0x8007);
    put_zeros(&palette, 28);
    return SET({head, sizeof head}, SET({first, sizeof first}, {second, sizeof second}), SET(copy_of(&palette)));
}

/* A cartridge whose root set holds a bank of objects and one of pictures. */
static Layout made_layout(Source *source, Bytes objects, Bytes pictures)
{
    Buffer image = {0};
    put_bytes(&image, made_cartridge(ROOT));
    put_bytes(&image, SET(objects, pictures));
    put_zeros(&image, -image.size % 4); /* an image of a cartridge is whole words */
    *source = n64_source(copy_of(&image));
    return (Layout){.pack = "demo", .sha256 = source->sha256, .root = ROOT, .slots = {{"objects", 0}, {"pictures", 1}}};
}

/* One triangle with the picture that the first byte of the object names. */
static Batches made_triangle(int texture)
{
    Batch batch = {.skin = {.texture = texture}, .colour = {255, 0, 0, 255}, .double_sided = true, .corner_count = 3,
                   .corners = mem(3, sizeof *batch.corners)};
    batch.corners[1] = (Corner){.joint = 2, .position = {{7, 0, 0}}, .uv = {2, 0}, .added = {0, 4, 0}};
    batch.corners[2] = (Corner){.position = {{0, -9, 0}}, .uv = {0, 2}, .stored = {1, 2, 200}, .flags = 0x80};
    PUSH(&batch.faces, (Face){{0, 1, 2}});
    Batches out = {0};
    PUSH(&out, batch);
    return out;
}

static size_t made_variants(Bytes object) { return object.data[1]; }

/* The second variant draws nothing. */
static Batches made_read(Bytes object, size_t variant, const Ints *grey)
{
    (void)grey;
    return variant ? (Batches){0} : made_triangle((int)object.data[0] - 1);
}

static const ShapeReader MADE = {made_variants, made_read};

static void every_number_is_a_file_or_empty(void)
{
    static const uint8_t textured[] = {1, 2}, plain_one[] = {0, 1};
    Source source;
    Layout layout = made_layout(&source, SET({textured, 2}, {0}, {plain_one, 2}), SET(colour_picture(), {0}, grey_picture()));
    Pack pack = pack_new("demo", &source, "demo", "1");
    shapes_export(&pack, &layout, &MADE);

    const Json *pictures = pack_json(&pack, "data/demo/pictures.json"), *rows = json_get(pictures, "rows");
    CHECK(json_get_int(pictures, "pictures") == 3 && json_get_int(pictures, "written") == 2 && json_get_int(pictures, "empty") == 1);
    CHECK(json_get(rows->items[1], "empty")->truth && !json_find(rows->items[1], "files"));
    CHECK(json_get(rows->items[2], "grey")->truth && json_get(rows->items[2], "files")->count == 2);
    Picture colour = png_read(pack_bytes(&pack, "textures/demo/pictures/0000_00.png"));
    CHECK(colour.width == 2 && colour.height == 2 && colour.rgba[0] == 255 && colour.rgba[1] == 0 && colour.rgba[3] == 255);
    Picture grey = png_read(pack_bytes(&pack, "textures/demo/pictures/0002_01.png"));
    CHECK(grey.rgba[0] == 0x80 && grey.rgba[1] == 0x80 && grey.rgba[2] == 0x80 && grey.rgba[3] == 7);

    const Json *shapes = pack_json(&pack, "data/demo/shapes.json");
    rows = json_get(shapes, "rows");
    CHECK(json_get_int(shapes, "objects") == 3 && json_get_int(shapes, "shapes") == 4);
    CHECK(json_get_int(shapes, "written") == 2 && json_get_int(shapes, "empty") == 2 && rows->count == 4);
    CHECK(!strcmp(json_get_text(rows->items[0], "file"), "models/demo/shapes/0000_00.glb"));
    CHECK(json_get(rows->items[1], "empty")->truth && json_get_int(rows->items[1], "variant") == 1);
    CHECK(json_get(rows->items[2], "empty")->truth && json_get_int(rows->items[2], "object") == 1);
    CHECK(!strcmp(json_get_text(rows->items[3], "file"), "models/demo/shapes/0002_00.glb"));
    CHECK(json_get_int(rows->items[3], "triangles") == 1 && json_get_int(rows->items[3], "vertices") == 3);
}

static void a_shape_holds_the_stored_numbers(void)
{
    static const uint8_t textured[] = {1, 1}, plain_one[] = {0, 1};
    Source source;
    Layout layout = made_layout(&source, SET({textured, 2}, {plain_one, 2}), SET(colour_picture()));
    Pack pack = pack_new("demo", &source, "demo", "1");
    shapes_export(&pack, &layout, &MADE);

    Bytes blob;
    const Json *model = glb_parts(pack_bytes(&pack, "models/demo/shapes/0000_00.glb"), &blob);
    const Json *primitive = json_get(json_get(model, "meshes")->items[0], "primitives")->items[0];
    const Json *attributes = json_get(primitive, "attributes");
    Doubles places = glb_numbers(model, blob, json_get_int(attributes, "POSITION"), nullptr);
    Doubles uvs = glb_numbers(model, blob, json_get_int(attributes, "TEXCOORD_0"), nullptr);
    Doubles joints = glb_numbers(model, blob, json_get_int(attributes, "_JOINT"), nullptr);
    Doubles stored = glb_numbers(model, blob, json_get_int(attributes, "_STORED"), nullptr);
    CHECK(places.items[3] == 7 && places.items[7] == -9 && uvs.items[2] == 1 && uvs.items[5] == 1);
    CHECK(joints.items[1] == 2 && stored.items[8] == 200 && json_find(attributes, "_ADDED"));
    const Json *material = json_get(model, "materials")->items[0], *extras = json_get(material, "extras");
    CHECK(!strcmp(json_get_text(extras, "image"), "textures/demo/pictures/0000_00.png") && json_get(material, "doubleSided")->truth);
    CHECK(!strcmp(json_get_text(material, "alphaMode"), "MASK")); /* one texel of the picture is clear */

    model = glb_parts(pack_bytes(&pack, "models/demo/shapes/0001_00.glb"), &blob);
    CHECK(json_find(json_get(json_get(model, "materials")->items[0], "pbrMetallicRoughness"), "baseColorFactor"));
}

static void what_does_not_read_refuses_the_pack(void)
{
    static const uint8_t wrong[] = {5, 1};
    static const uint8_t head[] = {2, 0, 1, 1};
    Source source;
    Layout layout = made_layout(&source, SET({wrong, 2}), SET(colour_picture()));
    Pack pack = pack_new("demo", &source, "demo", "1");
    REFUSED("names the picture 4", shapes_export(&pack, &layout, &MADE));
    layout = made_layout(&source, no_set(), SET(SET({head, sizeof head}, no_set(), no_set())));
    Pack other = pack_new("demo", &source, "demo", "1");
    REFUSED("texture format 2", shapes_export(&other, &layout, &MADE));
}

static void a_member_of_no_bytes_is_blank(void)
{
    static const uint8_t zeros[9] = {0};
    CHECK(shapes_blank((Bytes){0}) && shapes_blank((Bytes){zeros, 8}));
    CHECK(!shapes_blank((Bytes){zeros, 9}) && !shapes_blank(bytes_text("a")));
}

/* Vertices with the places (n, 2n, 3n), the last one with the flag of a kept colour. */
static Bytes made_vertices(bool planes)
{
    enum { COUNT_OF = 3, STRIDE = 16 };
    uint8_t row[COUNT_OF][STRIDE] = {0};
    for (size_t i = 0; i < COUNT_OF; i++) {
        row[i][1] = (uint8_t)i;
        row[i][3] = (uint8_t)(2 * i);
        row[i][5] = (uint8_t)(3 * i);
        row[i][13] = 127;
    }
    row[2][7] = KEEPS_COLOUR;
    Buffer out = {0};
    put_be32(&out, STRIDE);
    put_be32(&out, COUNT_OF);
    for (size_t i = 0; i < COUNT_OF * STRIDE; i++) {
        put_u8(&out, planes ? row[i % COUNT_OF][i / COUNT_OF] : row[i / STRIDE][i % STRIDE]);
    }
    return copy_of(&out);
}

/* The commands of one untextured batch of the later games: a load of three vertices and a triangle. */
static Bytes made_commands(void)
{
    Buffer head = {0};
    put_be32(&head, UINT32_MAX);
    put_zeros(&head, 20);
    return SET(SET(copy_of(&head), WORDS(0x2003, 0x8022, 0x0000)));
}

static void a_third_game_object_has_two_sets_a_variant(void)
{
    Bytes object = SET({0}, SET(SET(made_vertices(false)), made_commands(), no_set(), no_set()));
    CHECK(TUROK3_SHAPES.variants(object) == 2);
    Ints grey = {0};
    Batches first = TUROK3_SHAPES.read(object, 0, &grey);
    CHECK(first.count == 1 && first.items[0].faces.count == 1 && first.items[0].corners[2].position.v[2] == 6);
    CHECK(!TUROK3_SHAPES.read(object, 1, &grey).count);
    CHECK(TUROK3_SHAPES.variants(SET({0}, {0})) == 1 && !TUROK3_SHAPES.read(SET({0}, {0}), 0, &grey).count);
}

static void a_second_game_object_has_a_block_a_variant(void)
{
    Bytes object = SET({0}, SET(SET(made_vertices(true), {0}), {0}, SET(made_commands(), no_set()), no_set()), {0});
    CHECK(TUROK2_SHAPES.variants(object) == 2);
    Ints grey = {0};
    Batches first = TUROK2_SHAPES.read(object, 0, &grey);
    CHECK(first.count == 1 && first.items[0].faces.count == 1 && first.items[0].corners[1].position.v[1] == 2);
    CHECK(first.items[0].corners[1].normal.v[1] == 127 && first.items[0].corners[2].normal.v[1] == 0);
    CHECK(!TUROK2_SHAPES.read(object, 1, &grey).count);
}

static void a_first_game_object_holds_a_batch_in_its_node(void)
{
    Buffer head = {0}, links = {0}, indices = {0};
    put_be32(&head, 5);
    put_be32(&head, FLAG_DOUBLE);
    put_be32(&head, 0x11223344);
    put_be32(&head, 0x55667788);
    put_be32(&head, 0);
    put_be32(&links, 4);
    put_be32(&links, 0);
    put_be32(&indices, 2);
    put_be32(&indices, 1);
    put_be16(&indices, 0x0022);
    Bytes batch = SET(copy_of(&head), copy_of(&indices), made_vertices(true));
    Bytes node = SET(copy_of(&links), {0}, SET(SET(batch)));
    Bytes object = SET({0}, SET({0}, SET(node)));
    Ints grey = {0};
    PUSH(&grey, 5);
    Batches found = TUROK1_SHAPES.read(object, 0, &grey);
    CHECK(TUROK1_SHAPES.variants(object) == 1 && found.count == 1);
    CHECK(found.items[0].skin.texture == 5 && found.items[0].skin.tinted && found.items[0].double_sided);
    CHECK(found.items[0].skin.tint.light == 0x11223344 && found.items[0].corners[1].stored[1] == 127);
    CHECK(!TUROK1_SHAPES.read(SET({0}, {0}), 0, &grey).count);
}

TestList shapes_tests(void)
{
    static const Test tests[] = {
        {"every_number_is_a_file_or_empty", every_number_is_a_file_or_empty},
        {"a_shape_holds_the_stored_numbers", a_shape_holds_the_stored_numbers},
        {"what_does_not_read_refuses_the_pack", what_does_not_read_refuses_the_pack},
        {"a_member_of_no_bytes_is_blank", a_member_of_no_bytes_is_blank},
        {"a_third_game_object_has_two_sets_a_variant", a_third_game_object_has_two_sets_a_variant},
        {"a_second_game_object_has_a_block_a_variant", a_second_game_object_has_a_block_a_variant},
        {"a_first_game_object_holds_a_batch_in_its_node", a_first_game_object_holds_a_batch_in_its_node},
    };
    return (TestList){tests, COUNT(tests)};
}
