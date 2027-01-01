/* The codecs of a disc image and the forms of the console. */
#include "core/sha256.h"
#include "disc/codec.h"
#include "disc/disc.h"
#include "made_disc.h"
#include "core/deflate.h"
#include "core/system.h"
#include "ps2/ps2.h"
#include "test.h"

/* 1618 bytes of text, a ramp and zeros, packed by another program. */
static const uint8_t PACKED[] = {
    0x00, 0x18, 0x08, 0x08, 0xc7, 0xe2, 0x21, 0x98, 0x9a, 0x0a, 0x4e, 0x5b, 0x92, 0xad, 0x9f, 0x01, 0x4d, 0xbe, 0xdc, 0xaf,
    0xc9, 0xe3, 0xd4, 0x6e, 0x46, 0x6a, 0x34, 0x35, 0xf1, 0x8a, 0x26, 0x08, 0xfe, 0xce, 0x25, 0x1f, 0x73, 0x38, 0x07, 0xa2,
    0xfe, 0xc3, 0xd5, 0x86, 0xa8, 0x58, 0xaf, 0x9e, 0x8c, 0x49, 0x1e, 0x4b, 0x0d, 0x0f, 0x45, 0x16, 0xf1, 0xdd, 0x57, 0x0c,
    0x36, 0x5c, 0x7e, 0x4f, 0x70, 0xf4, 0x26, 0x8b, 0xac, 0x7f, 0x69, 0x89, 0xa4, 0xdc, 0x00, 0x09, 0x57, 0x53, 0xf5, 0x7c,
    0x25, 0x76, 0xa2, 0x53, 0xe0, 0xc1, 0x7b, 0x46, 0x0a, 0xbe, 0x56, 0xc7, 0xe8, 0xbd, 0x11, 0xaf, 0xe5, 0x9d, 0x66, 0xbb,
    0x11, 0xc9, 0x05, 0xae, 0x94, 0x6d, 0xad, 0x34, 0x0c, 0xa1, 0x9e, 0xe3, 0x37, 0xe8, 0x06, 0x3d, 0x50, 0xc0, 0x78, 0x48,
    0xbd, 0x00, 0xb4, 0x2f, 0x96, 0x06, 0x04, 0xb3, 0x49, 0x41, 0x42, 0x27, 0xc9, 0x94, 0xd2, 0xb6, 0x59, 0x37, 0xde, 0x26,
    0xa1, 0x45, 0x6e, 0x13, 0xe4, 0xb2, 0x29, 0xf3, 0x4e, 0x48, 0x3b, 0x16, 0xdb, 0x74, 0x87, 0x24, 0x66, 0x9f, 0xff, 0x9f,
    0x4a, 0xd4, 0x00,
};

static void lzma_unpacks_the_stream_of_another_packer(void)
{
    enum { SIZE = 1618 };
    uint8_t *out = mem(SIZE, 1);
    lzma_unpack((Bytes){PACKED, sizeof PACKED}, out, SIZE);
    CHECK(!strcmp(sha256_text((Bytes){out, SIZE}), "43b75daca060af22d06b1594eeaf2a655b89b358a3d2ed3fdf0cc62a54eac98e"));
    REFUSED("ends early", lzma_unpack((Bytes){PACKED, 40}, out, SIZE));
    REFUSED("start with zero", lzma_unpack((Bytes){PACKED + 1, 60}, out, SIZE));
}

static void hashes_and_checks_match_the_standards(void)
{
    static const uint8_t want[] = {0xa9, 0x99, 0x3e, 0x36, 0x47, 0x06, 0x81, 0x6a, 0xba, 0x3e,
                                   0x25, 0x71, 0x78, 0x50, 0xc2, 0x6c, 0x9c, 0xd0, 0xd8, 0x9d};
    Sha1 hash;
    uint8_t made[20];
    sha1_start(&hash);
    sha1_add(&hash, (const uint8_t *)"abc", 3);
    sha1_end(&hash, made);
    CHECK(!memcmp(made, want, sizeof want));
    CHECK(disc_crc(bytes_text("123456789")) == 0x29B1);
}

/* Writes bits from the high one on. */
static void add_bits(Buffer *out, size_t *held, uint32_t value, unsigned count)
{
    while (count--) {
        if (*held % 8 == 0) {
            put_u8(out, 0);
        }
        out->data[out->size - 1] |= (uint8_t)((value >> count & 1) << (7 - *held % 8));
        ++*held;
    }
}

static void flac_frames_give_stereo_samples(void)
{
    Buffer stream = {0};
    size_t held = 0;
    static const uint32_t head[][2] = {{0x7FFC, 15}, {0, 1}, {6, 4}, {9, 4}, {8, 4}, {0, 4}, {0, 8}, {3, 8}, {0, 8}}; /* 4 left and side */
    for (size_t i = 0; i < COUNT(head); i++) {
        add_bits(&stream, &held, head[i][0], head[i][1]);
    }
    add_bits(&stream, &held, 0, 8); /* left: one value for all */
    add_bits(&stream, &held, 100, 16);
    add_bits(&stream, &held, 9 << 1, 8); /* side: the order 1, so 10 and then the steps 1, -1 and 2 */
    add_bits(&stream, &held, 10, 17);
    add_bits(&stream, &held, 0, 2 + 4);
    add_bits(&stream, &held, 1, 4);
    static const uint32_t steps[] = {2, 1, 4}; /* the values 1, -1 and 2 with the sign in the low bit */
    for (size_t i = 0; i < 3; i++) {
        add_bits(&stream, &held, 1, steps[i] / 2 + 1);
        add_bits(&stream, &held, steps[i] % 2, 1);
    }
    add_bits(&stream, &held, 0, (unsigned)(-held % 8) + 16);
    uint8_t out[16];
    CHECK(flac_unpack(bytes_of(&stream), out, sizeof out) == stream.size);
    static const int sides[] = {10, 11, 10, 12};
    for (size_t i = 0; i < 4; i++) {
        CHECK(be16s((Bytes){out, 16}, 4 * i) == 100 && be16s((Bytes){out, 16}, 4 * i + 2) == 100 - sides[i]);
    }
    REFUSED("no FLAC frame", (void)flac_unpack(bytes_text("0123456789"), out, sizeof out));
}

static void a_texture_reads_back_from_the_order_of_a_32_bit_image(void)
{
    /* The first column of a block: a row of 8 bit pixels takes every other byte of the words that were sent. */
    enum { WIDE = 16, HIGH = 16 };
    uint8_t sent[WIDE * HIGH], seen[256] = {0};
    for (size_t i = 0; i < sizeof sent; i++) {
        sent[i] = (uint8_t)i;
    }
    Bytes out = gs_unswizzle((Bytes){sent, sizeof sent}, WIDE, HIGH, 8, 8);
    for (size_t i = 0; i < out.size; i++) {
        seen[out.data[i]]++;
    }
    for (size_t i = 0; i < 256; i++) {
        CHECK(seen[i] == 1); /* every byte is read once */
    }
    CHECK(out.size == 256 && out.data[0] == 0 && out.data[1] == 4);
    REFUSED("do not fit", (void)gs_unswizzle((Bytes){sent, 200}, WIDE, HIGH, 8, 8));
}

static void a_palette_swaps_two_bits_and_doubles_the_alpha(void)
{
    uint8_t stored[1024] = {0};
    stored[4 * 16] = 9; /* index 8 lies at 16 */
    stored[4 * 16 + 3] = 128;
    stored[3] = 64;
    const uint8_t *made = gs_palette((Bytes){stored, sizeof stored});
    CHECK(made[4 * 8] == 9 && made[4 * 8 + 3] == 255 && made[3] == 128);
}

static void a_sound_ends_and_repeats_by_its_flags(void)
{
    static const uint8_t blocks[48] = {[0] = 0x0C, [2] = 0x21, [16] = 0x0C, [17] = 6, [18] = 0xF1, [32] = 0x0C, [33] = 3};
    SpuSound sound = spu_decode((Bytes){blocks, sizeof blocks});
    CHECK(sound.count == 84 && sound.loops && sound.loop_start == 28);
    CHECK(sound.samples[0] == 1 && sound.samples[1] == 2 && sound.samples[28] == 1 && sound.samples[29] == -1);
    static const uint8_t mark[32] = {[0] = 0x0C, [17] = 7};
    sound = spu_decode((Bytes){mark, sizeof mark});
    CHECK(sound.count == 28 && !sound.loops);
    REFUSED("filter 5", (void)spu_decode((Bytes){(const uint8_t[16]){0x50}, 16}));
}

static void a_vif_stream_unpacks_its_vectors(void)
{
    /* no operation, then two vectors of three signed 16 bit numbers to quadword 2 */
    static const uint8_t stream[] = {0, 0, 0, 0, 2, 0, 2, 0x69, 1, 0, 0xFF, 0xFF, 3, 0, 4, 0, 5, 0, 0, 0x80};
    VifUnpacks made = vif_unpack((Bytes){stream, sizeof stream});
    CHECK(made.count == 1 && made.items[0].address == 2 && made.items[0].count == 2);
    CHECK(made.items[0].rows[0][1] == -1 && made.items[0].rows[0][3] == 0 && made.items[0].rows[1][2] == -32768);
    REFUSED("not read here", (void)vif_unpack((Bytes){(const uint8_t *)"\0\0\0\x20", 4}));
}

static const char PLACE[] = "/tmp/moa-mods-disc-test";

static const char *put_image(const char *ending, Bytes data)
{
    const char *path = text("%s.%s", PLACE, ending);
    FILE *file = file_open(path, FILE_TO_WRITE);
    const bool whole = fwrite(data.data, 1, data.size, file) == data.size;
    CHECK(!fclose(file) && whole);
    return path;
}

/* Every form of one disc has one mark, one digest and the same files. */
static void a_disc_is_the_same_in_every_form(void)
{
    const Bytes iso = made_iso("MADE", "hello"), bin = made_bin(iso, 16);
    const Bytes sheet = bytes_text("FILE \"moa-mods-disc-test.bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n");
    const char *digest = sha256_text(iso), *mark = nullptr;
    const MadeFile plain[] = {{"readme.txt", bytes_text("a text")}, {"disc.iso", iso}};
    const MadeFile both[] = {{"moa-mods-disc-test.cue", sheet}, {"moa-mods-disc-test.bin", bin}};
    const MadeFile chd[] = {{"folder/disc.chd", made_chd(iso)}};
    Buffer padded = {0};
    put_bytes(&padded, iso);
    put_zeros(&padded, 5 * DISC_SECTOR); /* behind the volume */
    (void)put_image("bin", bin);
    const struct {
        const char *ending;
        Bytes data;
    } forms[] = {{"iso", iso}, {"bin", bin}, {"cue", sheet}, {"bin", made_bin(iso, 24)}, {"chd", made_chd(iso)}, {"iso", bytes_of(&padded)},
                 {"zip", made_zip(plain, 2, false)}, {"zip", made_zip(plain, 2, true)}, {"zip", made_zip(both, 2, false)}, {"zip", made_zip(chd, 1, true)}};
    for (size_t i = 0; i < COUNT(forms); i++) {
        Disc *disc = disc_open(put_image(forms[i].ending, forms[i].data));
        mark = mark ? mark : disc_mark(disc);
        CHECK(!strcmp(disc->volume, "MADE") && disc->sectors == MADE_SECTORS && !strcmp(disc_mark(disc), mark));
        CHECK(same_bytes(disc_read_file(disc, "DATA/HELLO.TXT"), bytes_text("hello")));
        const size_t start = 400 * DISC_SECTOR + 77, end = start + 3 * DISC_SECTOR; /* far into the file, and then before it */
        CHECK(same_bytes(disc_read(disc, "NOISE.BIN", start, end), cut(iso, 21 * DISC_SECTOR + start, 21 * DISC_SECTOR + end)));
        CHECK(same_bytes(disc_read(disc, "NOISE.BIN", 5, 50), cut(iso, 21 * DISC_SECTOR + 5, 21 * DISC_SECTOR + 50)));
        CHECK(!strcmp(disc_prove(disc), digest));
        store_close_all();
    }
    Disc *other = disc_open(put_image("iso", made_iso("MADE", "another one")));
    CHECK(strcmp(disc_mark(other), mark) != 0);
    store_close_all();
    const MadeFile two[] = {{"a.iso", iso}, {"b.iso", iso}};
    REFUSED("more than one disc", (void)disc_open(put_image("zip", made_zip(two, 2, false))));
    REFUSED("cut short", (void)disc_open(put_image("iso", cut(iso, 0, iso.size - DISC_SECTOR))));
    uint8_t *broken = mem(iso.size, 1);
    const Bytes packed = made_chd(iso);
    memcpy(broken, packed.data, packed.size);
    broken[packed.size / 2] ^= 1;
    REFUSED("", (void)disc_prove(disc_open(put_image("chd", (Bytes){broken, packed.size}))));
    REFUSED("holds no disc", (void)disc_open(put_image("iso", bytes_text("no disc"))));
    store_close_all();
    static const char *const endings[] = {"iso", "bin", "cue", "chd", "zip"};
    for (size_t i = 0; i < COUNT(endings); i++) {
        file_delete(text("%s.%s", PLACE, endings[i]));
    }
}

/* A file of an archive is found again at any place, without the bytes before it. */
static void a_packed_file_is_read_at_any_place(void)
{
    enum { SIZE = 40 << 20 };
    uint8_t *data = mem(SIZE, 1);
    uint32_t state = 9;
    for (size_t i = 0; i < SIZE; i++) {
        state = state * 1103515245 + 12345;
        data[i] = (uint8_t)(i / 4096 % 5 ? state >> 28 : i % 251);
    }
    const MadeFile files[] = {{"first", bytes_text("first")}, {"large", {data, SIZE}}};
    Bytes archive = made_zip(files, 2, true);
    const Stores held = store_members(store_open(put_image("zip", archive)));
    CHECK(held.count == 2 && store_size(held.items[1]) == SIZE && !strcmp(store_name(held.items[1]), "large"));
    static const size_t places[] = {SIZE - 10, 0, 30 << 20, 29 << 20, 9 << 20, (9 << 20) + 5, 100, SIZE / 2};
    for (size_t i = 0; i < COUNT(places); i++) {
        CHECK(same_bytes(store_bytes(held.items[1], places[i], 10), (Bytes){data + places[i], 10}));
    }
    CHECK(same_bytes(store_bytes(held.items[1], 3 << 20, 20 << 20), (Bytes){data + (3 << 20), 20 << 20}));
    REFUSED("ends early", (void)store_bytes(held.items[0], 3, 3));
    file_delete(text("%s.zip", PLACE));
    store_close_all();
}

TestList disc_tests(void)
{
    static const Test tests[] = {
        {"a_disc_is_the_same_in_every_form", a_disc_is_the_same_in_every_form},
        {"a_packed_file_is_read_at_any_place", a_packed_file_is_read_at_any_place},
        {"lzma_unpacks_the_stream_of_another_packer", lzma_unpacks_the_stream_of_another_packer},
        {"hashes_and_checks_match_the_standards", hashes_and_checks_match_the_standards},
        {"flac_frames_give_stereo_samples", flac_frames_give_stereo_samples},
        {"a_texture_reads_back_from_the_order_of_a_32_bit_image", a_texture_reads_back_from_the_order_of_a_32_bit_image},
        {"a_palette_swaps_two_bits_and_doubles_the_alpha", a_palette_swaps_two_bits_and_doubles_the_alpha},
        {"a_sound_ends_and_repeats_by_its_flags", a_sound_ends_and_repeats_by_its_flags},
        {"a_vif_stream_unpacks_its_vectors", a_vif_stream_unpacks_its_vectors},
    };
    return (TestList){tests, COUNT(tests)};
}
