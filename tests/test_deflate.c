/* Deflate streams of this library and of another packer, and the CRC-32 beside them. */
#include "core/deflate.h"
#include "test.h"

static bool comes_back(Bytes data, size_t most)
{
    Bytes packed = deflate_write(data);
    uint8_t *out = mem(data.size + 1, 1);
    size_t made, used;
    bool good = deflate_read(packed, out, data.size, &made, &used) && made == data.size && used == packed.size;
    if (!good || packed.size > most || !same_bytes((Bytes){out, made}, data)) {
        printf("%zu bytes in %zu packed ones do not come back\n", data.size, packed.size);
        return false;
    }
    return true;
}

static void packed_bytes_come_back(void)
{
    enum { SIZE = 300000 };
    uint8_t *data = mem(SIZE, 1);
    CHECK(comes_back((Bytes){data, 0}, 20) && comes_back((Bytes){data, 1}, 20) && comes_back((Bytes){data, SIZE}, 400));
    uint32_t state = 1;
    for (size_t i = 0; i < SIZE; i++) {
        state = state * 1103515245 + 12345;
        data[i] = (uint8_t)(state >> 23);
    }
    CHECK(comes_back((Bytes){data, SIZE}, SIZE + SIZE / 100)); /* nothing repeats */
    memcpy(data + 32767, data, 32767);
    memcpy(data + 100000, data + 100000 - 32768, 32768); /* a run from the far end of the window */
    CHECK(comes_back((Bytes){data, SIZE}, SIZE - 60000));
    for (size_t i = 0; i < SIZE; i++) {
        data[i] = (uint8_t)("a level of a game"[i % 17] + (i / 1000 % 3));
    }
    CHECK(comes_back((Bytes){data, SIZE}, 6000));
    for (size_t size = 2; size < 300; size++) {
        CHECK(comes_back((Bytes){data, size}, 120));
    }
}

/* Counts that grow as the Fibonacci numbers give the deepest tree, which has to be held to 15 bits. */
static void a_very_uneven_text_comes_back(void)
{
    Buffer out = {0};
    uint32_t before = 1, count = 1;
    for (unsigned letter = 0; letter < 24; letter++) {
        for (uint32_t i = 0; i < count; i++) {
            put_u8(&out, letter);
        }
        uint32_t next = before + count;
        before = count;
        count = next;
    }
    uint32_t state = 7;
    for (size_t i = out.size - 1; i > 0; i--) { /* no runs */
        state = state * 1103515245 + 12345;
        size_t other = (state >> 8) % (i + 1);
        uint8_t held = out.data[i];
        out.data[i] = out.data[other];
        out.data[other] = held;
    }
    CHECK(comes_back(bytes_of(&out), out.size / 2));
}

static void streams_of_another_packer_are_read(void)
{
    static const uint8_t fixed[] = {0xCB, 0x48, 0xCD, 0xC9, 0xC9, 0x07, 0x00, 0xFF}; /* and a byte that is not its own */
    static const uint8_t stored[] = {0x01, 0x03, 0x00, 0xFC, 0xFF, 'a', 'b', 'c'};
    uint8_t out[8];
    size_t made, used;
    CHECK(deflate_read((Bytes){fixed, sizeof fixed}, out, 5, &made, &used) && made == 5 && used == 7 && !memcmp(out, "hello", 5));
    CHECK(deflate_read((Bytes){stored, sizeof stored}, out, 8, &made, &used) && made == 3 && used == 8 && !memcmp(out, "abc", 3));
    CHECK(!deflate_read((Bytes){fixed, sizeof fixed}, out, 4, &made, nullptr)); /* no room */
    CHECK(!deflate_read((Bytes){stored, 7}, out, 8, &made, nullptr));
    CHECK(!deflate_read((Bytes){(const uint8_t *)"\x07", 1}, out, 8, &made, nullptr)); /* there is no fourth kind of block */
    CHECK(!deflate_read((Bytes){nullptr, 0}, out, 8, &made, nullptr));
}

/* A damaged stream is refused or gives other bytes, and it never leaves its room. */
static void a_damaged_stream_stays_in_its_room(void)
{
    enum { SIZE = 600 };
    uint8_t data[SIZE], *out = mem(SIZE, 1);
    for (size_t i = 0; i < SIZE; i++) {
        data[i] = (uint8_t)(i * i / 7);
    }
    Bytes packed = deflate_write((Bytes){data, SIZE});
    uint8_t *broken = mem(packed.size, 1);
    size_t made;
    for (size_t at = 0; at < 8 * packed.size; at++) {
        memcpy(broken, packed.data, packed.size);
        broken[at / 8] ^= (uint8_t)(1u << at % 8);
        (void)deflate_read((Bytes){broken, packed.size}, out, SIZE, &made, nullptr);
        CHECK(made <= SIZE);
    }
    for (size_t size = 0; size + 1 < packed.size; size++) {
        CHECK(!deflate_read(cut(packed, 0, size), out, SIZE, &made, nullptr));
    }
}

static void the_checksum_is_that_of_zip_and_png(void)
{
    Bytes digits = bytes_text("123456789");
    CHECK(crc32_add(0, digits) == 0xCBF43926 && crc32_add(0, (Bytes){0}) == 0);
    CHECK(crc32_add(crc32_add(0, cut(digits, 0, 4)), cut(digits, 4, 9)) == 0xCBF43926);
}

#define TEST(name) {#name, name}
TestList deflate_tests(void)
{
    static const Test tests[] = {TEST(packed_bytes_come_back), TEST(a_very_uneven_text_comes_back), TEST(streams_of_another_packer_are_read),
                                 TEST(a_damaged_stream_stays_in_its_room), TEST(the_checksum_is_that_of_zip_and_png)};
    return (TestList){tests, COUNT(tests)};
}
