#include "ps2/ps2.h"

enum { STCYCL = 0x01, STMOD = 0x05, UNPACK = 0x60, MASKED = 0x10 };

/* Whether a command brings no data. */
static bool is_bare(unsigned command)
{
    static const uint8_t bare[] = {0x00, 0x02, 0x03, 0x04, 0x06, 0x07, 0x10, 0x11, 0x13, 0x14, 0x15, 0x17};
    return memchr(bare, (int)command, sizeof bare) != nullptr;
}

static int64_t element(Bytes data, size_t number, unsigned bits, bool plain)
{
    if (bits == 32) {
        return le32(data, 4 * number);
    }
    int64_t value = bits == 16 ? (int64_t)le16(data, 2 * number) : (int64_t)u8(data, number);
    return !plain && value >> (bits - 1) ? value - (1 << bits) : value;
}

VifUnpacks vif_unpack(Bytes stream)
{
    VifUnpacks out = {0};
    for (size_t at = 0; at < stream.size;) {
        uint32_t word = le32(stream, at);
        unsigned command = word >> 24 & 0x7F, amount = word >> 16 & 0xFF, extra = word & 0xFFFF;
        at += 4;
        if (command < UNPACK) {
            NEED(is_bare(command) || command == STCYCL || (command == STMOD && !(extra & 3)), "the VIF command %#x is not read here",
                 command);
            NEED(command != STCYCL || extra >> 8 <= (extra & 0xFF), "a filling write of the VIF is not read here");
            continue;
        }
        size_t columns = (command >> 2 & 3) + 1, count = amount ? amount : 256;
        unsigned width = command & 3, bits = 32u >> width;
        NEED(width < 3 && !(command & MASKED), "the VIF form %#x is not read here", command);
        size_t size = columns * count * bits / 8;
        Bytes data = cut(stream, at, at + size);
        VifUnpack unpack = {.address = extra & 0x3FF, .rows = mem(count, sizeof *unpack.rows), .count = count};
        for (size_t i = 0; i < 4 * count; i++) {
            size_t field = i % 4 < columns ? i % 4 : 0; /* one column goes to all fields, and two or three leave the rest as zero */
            unpack.rows[i / 4][i % 4] =
                i % 4 < columns || columns == 1 ? element(data, i / 4 * columns + field, bits, extra & 0x4000) : 0;
        }
        PUSH(&out, unpack);
        at += (size + 3) & ~(size_t)3;
    }
    return out;
}

enum { PAGE = 8192, BLOCK = 256 };

/* Interleaves the bits of a block place, from the first bit of x on. */
static size_t interleaved(size_t x, size_t y)
{
    size_t out = 0;
    for (int bit = 0; bit < 3; bit++) {
        out |= (x >> bit & 1) << (2 * bit) | (y >> bit & 1) << (2 * bit + 1);
    }
    return out;
}

/* The byte of a pixel of a 32 bit image. A page is 64 by 32, a block 8 by 8. */
static size_t sent_place(size_t x, size_t y, size_t pages)
{
    size_t u = x % 8, v = y % 8, word = v / 2 * 16 + u / 2 * 4 + v % 2 * 2 + u % 2;
    return (y / 32 * pages + x / 64) * PAGE + interleaved(x % 64 / 8, y % 32 / 8) * BLOCK + word * 4;
}

/* The byte of a pixel of an 8 bit texture. A page is 128 by 64, a block 16 by 16 of 4 columns of 4 rows. Two of the four rows swap their
 * runs of 4 pixels, in turn by column. */
static size_t read_place(size_t x, size_t y, size_t pages)
{
    size_t u = x % 16, column = y % 16 / 4, row = y % 4, low = row >= 2;
    u ^= low != column % 2 ? 4 : 0;
    size_t place = u % 8 / 2 * 16 + u % 2 * 4 + u / 8 * 2;
    size_t block = interleaved(x % 128 / 16, y % 64 / 16);
    return (y / 64 * pages + x / 128) * PAGE + block * BLOCK + column * 64 + place + low + row % 2 * 8;
}

Bytes gs_unswizzle(Bytes sent, size_t width, size_t height, size_t sent_width, size_t sent_height)
{
    NEED(width && height && width <= 1024 && height <= 1024 && sent_width && sent_height && sent.size == 4 * sent_width * sent_height &&
             width * height <= sent.size,
         "%zu bytes do not fit a texture of %zu by %zu", sent.size, width, height);
    size_t pages = (sent_width + 63) / 64, size = pages * ((sent_height + 31) / 32) * PAGE;
    uint8_t *memory = mem(size, 1), *filled = mem(size, 1), *out = mem(width, height);
    for (size_t i = 0; i < sent_width * sent_height; i++) {
        size_t at = sent_place(i % sent_width, i / sent_width, pages);
        memcpy(memory + at, sent.data + 4 * i, 4);
        memset(filled + at, 1, 4);
    }
    pages = (width + 127) / 128;
    for (size_t i = 0; i < width * height; i++) {
        size_t at = read_place(i % width, i / width, pages);
        NEED(at < size && filled[at], "the texture reads memory that the sent image did not fill");
        out[i] = memory[at];
    }
    return (Bytes){out, width * height};
}

uint8_t *gs_palette(Bytes stored)
{
    NEED(stored.size == 1024, "%zu bytes are no palette of 256 colours", stored.size);
    uint8_t *out = mem(256, 4);
    for (size_t i = 0; i < 256; i++) {
        const uint8_t *colour = stored.data + 4 * ((i & 0xE7) | (i & 0x08) << 1 | (i & 0x10) >> 1); /* bits 3 and 4 are swapped */
        memcpy(out + 4 * i, colour, 3);
        unsigned alpha = (colour[3] * 255u + 64) / 128;
        out[4 * i + 3] = (uint8_t)(alpha > 255 ? 255 : alpha);
    }
    return out;
}

enum { SPU_BLOCK = 16, SPU_SAMPLES = 28, SPU_END = 1, SPU_REPEAT = 2, SPU_START = 4, SPU_MARK = 7 };

SpuSound spu_decode(Bytes data)
{
    static const int filters[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}}; /* in 64ths */
    NEED(data.size && data.size % SPU_BLOCK == 0, "%zu bytes are no whole sound blocks", data.size);
    SpuSound out = {.samples = mem(data.size / SPU_BLOCK * SPU_SAMPLES, sizeof *out.samples)};
    int first = 0, second = 0;
    bool started = false;
    for (size_t at = 0; at < data.size; at += SPU_BLOCK) {
        const uint8_t *block = data.data + at;
        unsigned shift = block[0] & 15, filter = block[0] >> 4, flags = block[1];
        if (flags == SPU_MARK) {
            break;
        }
        NEED(filter < COUNT(filters) && shift <= 12 && flags < SPU_MARK, "the sound block at %#zx has filter %u, shift %u and flags %u",
             at, filter, shift, flags);
        if (flags & SPU_START) {
            out.loop_start = out.count;
            started = true;
        }
        for (size_t i = 0; i < SPU_SAMPLES; i++) {
            int nibble = block[2 + i / 2] >> (i % 2 ? 4 : 0) & 15;
            nibble -= (nibble & 8) * 2;
            int value = (nibble * 4096 >> shift) + ((first * filters[filter][0] + second * filters[filter][1] + 32) >> 6);
            value = value < -32768 ? -32768 : value > 32767 ? 32767 : value;
            out.samples[out.count++] = (int16_t)value;
            second = first;
            first = value;
        }
        if (flags & SPU_END) {
            out.loops = started && flags & SPU_REPEAT;
            break;
        }
    }
    return out;
}
