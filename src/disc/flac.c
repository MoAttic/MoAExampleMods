#include "disc/codec.h"

enum { LARGEST_BLOCK = 65536, HIGHEST_ORDER = 32, SYNC = 0x7FFC, DEPTH = 16 };
enum { LEFT_SIDE = 8, SIDE_RIGHT = 9, MID_SIDE = 10 }; /* how the two channels are stored */

static unsigned zeros(HighBits *bits)
{
    unsigned out = 0;
    while (!high_bits(bits, 1)) {
        out++;
    }
    return out;
}

/* Adds the stored errors to what the samples before foretell. */
static void restore(HighBits *bits, int32_t *out, size_t block, size_t order, const int32_t *weights, unsigned shift)
{
    unsigned method = high_bits(bits, 2), width = 4 + method;
    NEED(method < 2, "FLAC has a reserved residual form");
    size_t parts = (size_t)1 << high_bits(bits, 4), each = block / parts;
    NEED(each * parts == block && each >= order, "FLAC has a wrong count of parts");
    size_t at = order;
    for (size_t part = 1; part <= parts; part++) {
        unsigned parameter = high_bits(bits, width);
        bool plain = parameter == (1u << width) - 1;
        unsigned size = plain ? high_bits(bits, 5) : 0;
        for (; at < part * each; at++) {
            int32_t error;
            if (plain) {
                error = high_signed(bits, size);
            } else {
                uint32_t high = zeros(bits), value = high << parameter | high_bits(bits, parameter);
                error = (int32_t)(value >> 1) ^ -(int32_t)(value & 1);
            }
            int64_t foretold = 0;
            for (size_t k = 0; k < order; k++) {
                foretold += (int64_t)weights[k] * out[at - 1 - k];
            }
            out[at] = (int32_t)(error + (foretold >> shift));
        }
    }
}

static void read_channel(HighBits *bits, int32_t *out, size_t block, unsigned depth)
{
    static const int32_t fixed[5][4] = {{0}, {1}, {2, -1}, {3, -3, 1}, {4, -6, 4, -1}};
    NEED(!high_bits(bits, 1), "FLAC lost its place");
    unsigned kind = high_bits(bits, 6), wasted = high_bits(bits, 1) ? 1 + zeros(bits) : 0;
    NEED(wasted < depth, "FLAC wastes all bits of a sample");
    depth -= wasted;
    if (kind < 2) {
        for (size_t i = 0; i < block; i++) {
            out[i] = kind || !i ? high_signed(bits, depth) : out[0];
        }
    } else {
        NEED((kind >= 8 && kind <= 12) || kind >= 32, "FLAC has a reserved subframe %u", kind);
        size_t order = kind < 32 ? kind - 8 : kind - 31;
        int32_t weights[HIGHEST_ORDER] = {0};
        unsigned shift = 0;
        NEED(order <= block, "a FLAC block is shorter than its order");
        for (size_t i = 0; i < order; i++) {
            out[i] = high_signed(bits, depth);
        }
        if (kind < 32) {
            memcpy(weights, fixed[order], sizeof fixed[order]);
        } else {
            unsigned precision = high_bits(bits, 4) + 1;
            int32_t stored = high_signed(bits, 5);
            NEED(stored >= 0, "FLAC has a wrong shift");
            shift = (unsigned)stored;
            for (size_t i = 0; i < order; i++) {
                weights[i] = high_signed(bits, precision);
            }
        }
        restore(bits, out, block, order, weights, shift);
    }
    for (size_t i = 0; wasted && i < block; i++) {
        out[i] = (int32_t)((uint32_t)out[i] << wasted);
    }
}

static size_t read_block_size(HighBits *bits, unsigned code)
{
    NEED(code, "FLAC has a reserved block size");
    return code == 1  ? 192
           : code < 6  ? (size_t)576 << (code - 2)
           : code == 6 ? high_bits(bits, 8) + 1
           : code == 7 ? high_bits(bits, 16) + 1
                       : (size_t)256 << (code - 8);
}

size_t flac_unpack(Bytes in, uint8_t *out, size_t size)
{
    static int32_t left[LARGEST_BLOCK], right[LARGEST_BLOCK];
    HighBits bits = {.data = in};
    for (size_t done = 0; done < size;) {
        NEED(high_bits(&bits, 15) == SYNC, "no FLAC frame starts here");
        (void)high_bits(&bits, 1);
        unsigned size_code = high_bits(&bits, 4), rate_code = high_bits(&bits, 4), form = high_bits(&bits, 4);
        unsigned depth = high_bits(&bits, 4);
        NEED(depth == 8 || depth == 0, "the FLAC frame is not 16 bit");
        NEED(form == 1 || (form >= LEFT_SIDE && form <= MID_SIDE), "the FLAC frame is not stereo");
        for (unsigned lead = high_bits(&bits, 8); (lead & 0xC0) == 0xC0; lead = lead << 1 & 0xFF) {
            (void)high_bits(&bits, 8); /* the frame number, coded like UTF-8 */
        }
        size_t block = read_block_size(&bits, size_code);
        (void)high_bits(&bits, rate_code == 12 ? 8 : rate_code > 12 ? 16 : 0);
        (void)high_bits(&bits, 8); /* the check of the hunk covers the whole output */
        read_channel(&bits, left, block, DEPTH + (form == SIDE_RIGHT));
        read_channel(&bits, right, block, DEPTH + (form == LEFT_SIDE || form == MID_SIDE));
        bits.at = (bits.at + 7) / 8 * 8;
        (void)high_bits(&bits, 16);
        NEED(4 * block <= size - done, "the FLAC frames do not fill the hunk");
        for (size_t i = 0; i < block; i++, done += 4) {
            int32_t a = left[i], b = right[i];
            if (form == LEFT_SIDE) {
                b = a - b;
            } else if (form == SIDE_RIGHT) {
                a += b;
            } else if (form == MID_SIDE) {
                int32_t mid = (int32_t)((uint32_t)a << 1) | (b & 1);
                a = (mid + b) >> 1;
                b = (mid - b) >> 1;
            }
            const uint8_t pair[4] = {(uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(b >> 8), (uint8_t)b};
            memcpy(out + done, pair, sizeof pair);
        }
    }
    return bits.at / 8;
}
