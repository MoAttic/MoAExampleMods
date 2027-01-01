/* Readers, writers and rules that every converter shares. */
#include <math.h>
#include <stdlib.h>

#include "core/assets.h"
#include "core/files.h"
#include "core/number.h"
#include "core/schema.h"
#include "core/seeds.h"
#include "core/sets.h"
#include "core/sha256.h"
#include "core/zip.h"
#include "test.h"

static void all_dump_orders_give_one_image(void)
{
    static const int orders[3][4] = {{0, 1, 2, 3}, {1, 0, 3, 2}, {3, 2, 1, 0}};
    Bytes z64 = made_cartridge(0x100);
    for (size_t i = 0; i < 3; i++) {
        uint8_t *turned = mem(z64.size, 1);
        for (size_t at = 0; at < z64.size; at++) {
            turned[at] = z64.data[at / 4 * 4 + (size_t)orders[i][at % 4]];
        }
        CHECK(same_bytes(to_z64((Bytes){turned, z64.size}), z64));
    }
    REFUSED("no Nintendo 64 image", (void)to_z64((Bytes){mem(256, 1), 256}));
}

static void a_source_names_its_serial_and_refuses_spans_outside(void)
{
    Source source = made_source();
    CHECK(!strcmp(json_get_text(source.identity, "serial"), "NTST") && json_get_int(source.identity, "revision") == 2);
    Json *row = SOURCE_SPAN(&source, 0, 0x100, {"slot", 3});
    CHECK(!strcmp(json_get_text(row, "end"), "0x00000100") && json_get_int(row, "slot") == 3);
    CHECK(!strcmp(json_get_text(row, "sha256"), source.sha256));
    REFUSED("leaves the image", (void)source_span_of(&source, 0, 257, nullptr, 0));
    REFUSED("leaves the image", (void)source_span_of(&source, 8, 8, nullptr, 0));
}

static void an_edition_tells_where_a_place_and_a_member_lie(void)
{
    static const Shift shifts[] = {{0x100, 0x180}};
    static const Run objects[] = {{5, 20, 1}, {7, 3, 2}}, pictures[] = {{0, 0, 4}, {5, 6, 3}};
    static const Numbering members[] = {{"objects", objects, COUNT(objects)}};
    static const Edition edition = {.serial = "NUS-NTSE-USA", .shifts = shifts, .shift_count = 1, .pictures = pictures, .picture_runs = COUNT(pictures),
                                    .picture_count = 9, .members = members, .member_banks = 1};
    const Source plain = {0}, other = {.edition = &edition};
    CHECK(source_place(&plain, 0x100) == 0x100 && source_place(&other, 0x100) == 0x180);
    REFUSED("where 0x104 lies", (void)source_place(&other, 0x104));
    CHECK(source_member(&plain, "objects", 8) == 8 && source_member(&other, "objects", 8) == 4 && source_member(&other, "objects", 5) == 20);
    CHECK(source_member(&other, "actors", 8) == 8); /* a bank that it does not name has the numbers of the reference */
    REFUSED("which of its objects is the 6", (void)source_member(&other, "objects", 6));
    pictures_of(&edition);
    /* The reference lacks the pictures 4 and 5 of this one, which get the numbers 9 and 10, and then 9 of it gets 11. */
    CHECK(picture_number(-1) == -1 && picture_number(3) == 3 && picture_number(4) == 9 && picture_number(5) == 10);
    CHECK(picture_number(6) == 5 && picture_number(8) == 7 && picture_number(9) == 11);
    pictures_of(nullptr);
    CHECK(picture_number(5) == 5);
}

static void hashes_match_the_standard(void)
{
    CHECK(!strcmp(sha256_text(bytes_text("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK(!strcmp(sha256_text((Bytes){0}), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}

static void a_zip_holds_what_was_written(void)
{
    ZipFiles files = {0};
    PUSH(&files, (ZipFile){"a/one.txt", bytes_text("first")});
    PUSH(&files, (ZipFile){"b.bin", {(const uint8_t *)"\0\1\2", 3}});
    Bytes archive = zip_write(&files);
    CHECK(same_bytes(archive, zip_write(&files)));
    ZipFiles read = zip_read(archive);
    CHECK(read.count == 2 && !strcmp(read.items[0].name, "a/one.txt") && same_bytes(read.items[1].data, files.items[1].data));
    uint8_t *broken = mem(archive.size, 1);
    memcpy(broken, archive.data, archive.size);
    broken[30 + strlen("a/one.txt")] ^= 1U;
    REFUSED("checksum", (void)zip_read((Bytes){broken, archive.size}));
    REFUSED("no ZIP", (void)zip_read(bytes_text("this is no archive at all, not even a small one")));
}

/* Mixes flag bits and raw bytes in the order that the reader takes them. */
typedef struct {
    Buffer out;
    size_t width, word;
    unsigned used;
} Writer;

static void add_bits(Writer *w, const char *bits)
{
    for (; *bits; bits++) {
        if (*bits == ' ') {
            continue;
        }
        if (!w->used) {
            w->word = w->out.size;
            put_zeros(&w->out, w->width);
        }
        unsigned place = w->width == 2 ? w->used : 7 - w->used;
        w->out.data[w->word + place / 8] |= (uint8_t)((unsigned)(*bits - '0') << place % 8);
        w->used = (w->used + 1) % (8 * (unsigned)w->width);
    }
}

static void add_number(Writer *w, unsigned value, unsigned width)
{
    for (unsigned i = 0; i < width; i++) {
        add_bits(w, value >> i & 1U ? "1" : "0");
    }
}

static Bytes method2_stream(void)
{
    Writer w = {.width = 1};
    add_bits(&w, "00 0");
    put_text(&w.out, "A");
    add_bits(&w, "0");
    put_text(&w.out, "B");
    add_bits(&w, "110"); /* two bytes from 2 back */
    put_u8(&w.out, 1);
    add_bits(&w, "1111"); /* eleven bytes from 1 back */
    put_u8(&w.out, 3);
    add_bits(&w, "0");
    put_u8(&w.out, 0);
    add_bits(&w, "10111 0000"); /* a raw run of twelve */
    put_text(&w.out, "twelve bytes");
    add_bits(&w, "1111");
    put_u8(&w.out, 0);
    add_bits(&w, "0");
    return bytes_of(&w.out);
}

static Bytes method1_stream(void)
{
    static const unsigned widths[3][4] = {{0, 0, 1, 1}, {0, 1}, {1}}; /* runs 2 and 3, distance 1, length 0 */
    static const unsigned counts[3] = {4, 2, 1};
    Writer w = {.width = 2};
    add_bits(&w, "00");
    for (size_t i = 0; i < 3; i++) {
        add_number(&w, counts[i], 5);
        for (size_t k = 0; k < counts[i]; k++) {
            add_number(&w, widths[i][k], 4);
        }
    }
    add_number(&w, 2, 16);
    add_bits(&w, "0 0"); /* a run of 2, its extra bit clear */
    put_text(&w.out, "xy");
    add_bits(&w, "0 0");  /* back 2, length 2 */
    add_bits(&w, "1 00"); /* a run of 4 */
    put_text(&w.out, "last");
    return bytes_of(&w.out);
}

static void packed_blocks_unpack_and_every_damaged_byte_is_refused(void)
{
    const Bytes plains[] = {bytes_text("xyxylast"), bytes_text("ABABBBBBBBBBBBBtwelve bytes")};
    const Bytes streams[] = {method1_stream(), method2_stream()};
    for (unsigned method = 1; method <= 2; method++) {
        Bytes good = made_block(method, plains[method - 1], streams[method - 1]);
        CHECK(same_bytes(rnc_unpack(good), plains[method - 1]));
        for (size_t at = 0; at < good.size; at++) {
            if (at == 16 || at == 17) {
                continue; /* the leeway and the chunk count do not change the bytes */
            }
            uint8_t *bad = mem(good.size, 1);
            memcpy(bad, good.data, good.size);
            bad[at] ^= 0x41U;
            REFUSED("", (void)rnc_unpack((Bytes){bad, good.size}));
        }
    }
}

static void sets_hold_members_and_refuse_wrong_offsets(void)
{
    Bytes good = SET(bytes_text("one"), {0}, bytes_text("three"));
    BytesList read = members(good);
    CHECK(read.count == 3 && !read.items[1].size && same_bytes(read.items[2], bytes_text("three")));
    CHECK(members(made_set(nullptr, 0)).count == 0);
    static const uint32_t wrong[4][2] = {{4, 4}, {8, 12}, {12, 99}, {0, 1U << 20U}};
    good = SET(bytes_text("abcd"), bytes_text("efgh"));
    for (size_t i = 0; i < 4; i++) {
        uint8_t *bad = mem(good.size, 1);
        memcpy(bad, good.data, good.size);
        for (size_t k = 0; k < 4; k++) {
            bad[wrong[i][0] + k] = (uint8_t)(wrong[i][1] >> (24 - 8 * k));
        }
        REFUSED("set", (void)members((Bytes){bad, good.size}));
    }
}

static Bytes table_of(const char *body)
{
    Buffer out = {0};
    put_be32(&out, 2);
    put_be32(&out, 3);
    put_text(&out, body);
    return bytes_of(&out);
}

static void tables_read_in_the_form_that_the_caller_names(void)
{
    BytesList planes = table(table_of("abcABC"), 2, true, 0), plain_rows = table(table_of("aAbBcC"), 2, false, 0);
    for (size_t i = 0; i < 3; i++) {
        CHECK(same_bytes(planes.items[i], plain_rows.items[i]) && planes.items[i].data[1] == 'A' + i);
    }
    CHECK(table(table_of("aAbBcCtail"), 2, false, 4).count == 3);
    REFUSED("does not end", (void)table(table_of("aAbBcCtail"), 2, false, 0));
    REFUSED("does not end", (void)table(table_of("aAbBc"), 2, false, 0));
    REFUSED("stride", (void)table(table_of("aAbBcC"), 4, false, 0));
}

static void numbers_have_one_text(void)
{
    static const struct {
        double value;
        const char *text;
    } rows[] = {{0, "0.0"},       {-0.0, "-0.0"},   {1, "1.0"},          {0.1, "0.1"},     {-2.5, "-2.5"},
                {1e-05, "1e-05"}, {0.0001, "0.0001"}, {123456789, "123456789.0"}, {1e16, "1e+16"}, {1.5e-7, "1.5e-07"},
                {1 / 3.0, "0.3333333333333333"}, {9007199254740992, "9007199254740992.0"}};
    for (size_t i = 0; i < COUNT(rows); i++) {
        char out[32];
        number_text(rows[i].value, out);
        CHECK(!strcmp(out, rows[i].text));
        CHECK(strtod(out, nullptr) == rows[i].value);
    }
}

static void rounding_goes_half_to_even_on_the_binary_value(void)
{
    CHECK(rounded(2.675, 2) == 2.67 && rounded(0.125, 2) == 0.12 && rounded(0.375, 2) == 0.38);
    CHECK(whole(0.5) == 0 && whole(1.5) == 2 && whole(-0.5) == 0 && whole(-1.5) == -2 && whole(2.4) == 2);
    CHECK(modulo(-1, 3) == 2 && modulo(5.5, 2) == 1.5 && modulo(4, 2) == 0);
    CHECK(total((double[]){1e16, 1, -1e16}, 3) == 1);
    CHECK(length_of((double[]){3, 4, 12}, 3) == 13);
}

static void json_reads_and_writes_the_same_values(void)
{
    const char *source = "{\"b\": [1, 2.5, -3e-2, true, null, \"\\u00e9\\ud83d\\ude00\\n\"], \"a\": {}, \"c\": []}";
    Json *value = json_read(bytes_text(source), "made");
    Bytes compact = json_write(value, true);
    CHECK(same_bytes(compact, bytes_text("{\"a\":{},\"b\":[1,2.5,-0.03,true,null,\"\\u00e9\\ud83d\\ude00\\n\"],\"c\":[]}\n")));
    CHECK(json_equal(json_read(json_write(value, false), "again"), value));
    CHECK(same_bytes(json_write(json_read(bytes_text("[1,{\"a\":2}]"), "made"), false),
                     bytes_text("[\n 1,\n {\n  \"a\": 2\n }\n]\n")));
    static const char *const wrong[] = {"", "{", "[1,]", "{\"a\" 1}", "01", "[1] 2", "\"open", "nul", "[1e999]", "{\"a\":1,}"};
    for (size_t i = 0; i < COUNT(wrong); i++) {
        REFUSED("", (void)json_read(bytes_text(wrong[i]), "made"));
    }
}

static void patterns_fit_whole_texts(void)
{
    static const struct {
        const char *pattern, *value;
        bool fits;
    } rows[] = {
        {"[a-z0-9][a-z0-9_-]{0,63}", "turok-1", true}, {"[a-z0-9][a-z0-9_-]{0,63}", "-x", false}, {".{1,4}", "h\xC3\xA9llo", false},
        {".{1,5}", "h\xC3\xA9llo", true},              {"[a-z]+(/[a-z.]+)+", "a/b.c/d", true},    {"[a-z]+(/[a-z.]+)+", "a//b", false},
        {"0x[0-9a-f]{8,}", "0x0123456789", true},      {"0x[0-9a-f]{8,}", "0x012", false},        {"run|jump|move-[0-9]{4}", "move-0012", true},
        {"run|jump|move-[0-9]{4}", "runs", false},     {"[0-9]+(\\.[0-9]+)*", "1.20.3", true},    {"[0-9]+(\\.[0-9]+)*", "1.", false},
        {"(a|ab)(c|bcd)", "abcd", true},               {"(a*)*b", "aaaaaaaaaaaaaaaaaaaaaaaac", false},
    };
    for (size_t i = 0; i < COUNT(rows); i++) {
        CHECK(pattern_fits(rows[i].pattern, rows[i].value) == rows[i].fits);
    }
}

static void schemas_name_the_first_break(void)
{
    const Json *schema = json_read(bytes_text("{\"type\": \"object\", \"additionalProperties\": false, \"required\": [\"n\"], \"properties\": "
                                              "{\"n\": {\"type\": \"integer\", \"minimum\": 1, \"maximum\": 3}, \"l\": {\"type\": \"array\", "
                                              "\"maxItems\": 1, \"items\": {\"$ref\": \"vec3\"}}}}"),
                                   "schema");
    schema_check(json_read(bytes_text("{\"n\": 2, \"l\": [[0, 1.5, 2]]}"), "value"), schema, "$");
    static const char *const wrong[][2] = {{"{}", "n is missing"},         {"{\"n\": 4}", "$.n: 4 is out of range"},
                                           {"{\"n\": 1.0}", "no integer"}, {"{\"n\": true}", "no integer"},
                                           {"{\"n\": 1, \"x\": 1}", "x is not a known field"},
                                           {"{\"n\": 1, \"l\": [[1, 2]]}", "$.l[0]: 2 entries"}};
    for (size_t i = 0; i < COUNT(wrong); i++) {
        REFUSED(wrong[i][1], schema_check(json_read(bytes_text(wrong[i][0]), "value"), schema, "$"));
    }
    REFUSED("does not know", schema_check(json_int(1), json_read(bytes_text("{\"oneOf\": []}"), "schema"), "$"));
    REFUSED("no schema covers", schema_check_file("data/pack/other.json", bytes_text("{}")));
}

#define PERSON(title, more)                                                                                                    \
    "{\"schema\": \"motech.pack/1\", \"id\": \"mod\", \"kind\": \"modpak\", \"title\": \"Mod\", \"content\": {\"arenas\": [], "       \
    "\"weapons\": [], \"ammo_pools\": [], \"characters\": [{\"id\": \"a\", \"title\": \"" title "\", \"order\": 1, \"model\": \"models/mod/a.glb\", "      \
    "\"moves\": [\"run\"]" more "}]}}"
#define TEN "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9" /* five letters in ten bytes */

/* The game counts the bytes of a title and takes a boss, a part of a preview and cuts without a skin. */
static void a_pack_fits_what_the_game_takes(void)
{
    static const char file[] = "data/mod/pack.json";
    schema_check_file(file, bytes_text(PERSON(TEN TEN TEN "123456789", "")));
    REFUSED("more than 39 bytes", schema_check_file(file, bytes_text(PERSON(TEN TEN TEN TEN, ""))));
    schema_check_file(file, bytes_text(PERSON("A", ", \"boss\": true, \"preview\": {\"zoom\": 2}")));
    REFUSED("no boolean", schema_check_file(file, bytes_text(PERSON("A", ", \"boss\": 1"))));
    static const char flat[] = "{\"schema\": \"motech.pack/1\", \"id\": \"mod\", \"kind\": \"modpak\", \"title\": \"Mod\", "
                               "\"characters\": [], \"arenas\": [], \"weapons\": [], \"ammo_pools\": []}";
    REFUSED("content is missing", schema_check_file(file, bytes_text(flat)));
    const Json *skin = json_get(json_get(schema_load("monkeywars.gibs/1"), "properties"), "skin");
    schema_check(json_read(bytes_text("{\"texture\": \"textures/gibs/ember.png\"}"), "skin"), skin, "skin");
    schema_check(json_read(bytes_text("{}"), "skin"), skin, "skin");
}

/* A schema is found by the text that its files carry, and each file of the folder but the shared parts carries one of version 1. */
static void every_schema_is_named_by_its_text(void)
{
    static const char folder[] = "schemas/", end[] = ".1.schema.json";
    size_t count = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        const char *path = assets()->items[i].name, *name = path + strlen(folder);
        if (strncmp(path, folder, strlen(folder)) != 0 || !strcmp(name, "defs.json")) {
            continue;
        }
        if (!strcmp(name, "nav-settings.json")) {
            CHECK(!strcmp(json_get_text(nav_settings(), "schema"), "modinstaller.nav-settings/1"));
            continue;
        }
        NEED(strlen(name) > strlen(end) && !strcmp(name + strlen(name) - strlen(end), end), "%s has another name than its schema", path);
        const char *schema = text("%.*s/1", (int)(strlen(name) - strlen(end)), name);
        const Json *file = schema_load(schema), *needed = json_get(file, "required");
        bool asked = false;
        for (size_t k = 0; k < needed->count; k++) {
            asked = asked || !strcmp(needed->items[k]->text, "schema");
        }
        CHECK(asked && !strcmp(json_get_text(json_get(json_get(file, "properties"), "schema"), "const"), schema));
        CHECK(!strncmp(schema, "motech.", 7) || !strncmp(schema, "monkeywars.", 11) || !strncmp(schema, "modinstaller.", 13));
        count++;
    }
    CHECK(count == 34);
    REFUSED("has no version", (void)schema_load("motech.rig"));
}

static void a_glb_holds_what_was_added(void)
{
    static double place[] = {0, 1, 2, 3, -4, 5}, face[] = {0, 1, 1};
    Glb glb = glb_new();
    Doubles places = {place, 6, 6}, faces = {face, 3, 3};
    Json *first = glb_add(&glb, &places, "VEC3", FORM_F32, GL_VERTICES), *second = glb_add(&glb, &faces, "SCALAR", FORM_U16, GL_INDICES);
    CHECK(first->whole == 0 && second->whole == 1);
    Bytes file = glb_finish(&glb, json_object_of(nullptr, 0)), blob;
    CHECK(le32(file, 8) == file.size && file.size % 4 == 0);
    const Json *document = glb_parts(file, &blob);
    double low[3];
    json_numbers(json_get(json_get(document, "accessors")->items[0], "min"), low, 3);
    CHECK(low[0] == 0 && low[1] == -4 && low[2] == 2);
    Doubles read = glb_numbers(document, blob, 0, nullptr);
    CHECK(read.count == 6 && glb_numbers(document, blob, 1, nullptr).items[2] == 1);
    for (size_t i = 0; i < read.count; i++) {
        CHECK(read.items[i] == place[i]);
    }
    static double wrong[] = {NAN, 70000};
    REFUSED("do not fill", (void)glb_add(&glb, &(Doubles){place, 2, 2}, "VEC3", FORM_F32, GL_VERTICES));
    REFUSED("not finite", (void)glb_add(&glb, &(Doubles){wrong, 1, 1}, "SCALAR", FORM_F32, GL_VERTICES));
    REFUSED("does not fit", (void)glb_add(&glb, &(Doubles){wrong + 1, 1, 1}, "SCALAR", FORM_U16, GL_VERTICES));
}

static void a_png_holds_its_pixels(void)
{
    static const size_t WIDE = 200, HIGH = 100; /* more than one stored block */
    uint8_t *pixels = mem(WIDE * HIGH, 4);
    for (size_t i = 0; i < 4 * WIDE * HIGH; i++) {
        pixels[i] = (uint8_t)(i * 7);
    }
    Bytes file = png_write(WIDE, HIGH, pixels);
    Picture read = png_read(file);
    CHECK(read.width == WIDE && read.height == HIGH && !memcmp(read.rgba, pixels, 4 * WIDE * HIGH));
    REFUSED("leave a part", (void)png_read(cut(file, 0, file.size / 2)));
    REFUSED("no size", (void)png_write(0, 1, pixels));
    Bytes small = png_write_small(WIDE, HIGH, pixels);
    read = png_read(small);
    CHECK(read.width == WIDE && read.height == HIGH && !memcmp(read.rgba, pixels, 4 * WIDE * HIGH) && small.size < file.size);
}

static void a_wav_names_its_rate(void)
{
    static const int16_t samples[] = {0, -1, 256};
    Bytes file = wav_write(samples, 3, 22050);
    CHECK(file.size == 50 && le32(file, 24) == 22050 && le32(file, 28) == 44100 && le32(file, 40) == 6 && le16(file, 48) == 256);
}

TestList core_tests(void)
{
    static const Test tests[] = {
        {"all_dump_orders_give_one_image", all_dump_orders_give_one_image},
        {"a_source_names_its_serial_and_refuses_spans_outside", a_source_names_its_serial_and_refuses_spans_outside},
        {"an_edition_tells_where_a_place_and_a_member_lie", an_edition_tells_where_a_place_and_a_member_lie}, {"hashes_match_the_standard", hashes_match_the_standard},
        {"a_zip_holds_what_was_written", a_zip_holds_what_was_written},
        {"packed_blocks_unpack_and_every_damaged_byte_is_refused", packed_blocks_unpack_and_every_damaged_byte_is_refused},
        {"sets_hold_members_and_refuse_wrong_offsets", sets_hold_members_and_refuse_wrong_offsets},
        {"tables_read_in_the_form_that_the_caller_names", tables_read_in_the_form_that_the_caller_names},
        {"numbers_have_one_text", numbers_have_one_text},
        {"rounding_goes_half_to_even_on_the_binary_value", rounding_goes_half_to_even_on_the_binary_value},
        {"json_reads_and_writes_the_same_values", json_reads_and_writes_the_same_values},
        {"patterns_fit_whole_texts", patterns_fit_whole_texts},
        {"schemas_name_the_first_break", schemas_name_the_first_break},
        {"a_pack_fits_what_the_game_takes", a_pack_fits_what_the_game_takes},
        {"every_schema_is_named_by_its_text", every_schema_is_named_by_its_text},
        {"a_glb_holds_what_was_added", a_glb_holds_what_was_added},
        {"a_png_holds_its_pixels", a_png_holds_its_pixels},
        {"a_wav_names_its_rate", a_wav_names_its_rate},
    };
    return (TestList){tests, COUNT(tests)};
}
