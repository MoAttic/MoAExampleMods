/* The Huffman codec of a CHD: 256 codes of up to 16 bits, whose widths are packed in a small code of their own. Longer codes have the
 * smaller numbers, as in the map of the image. */
#include "disc/codec.h"

enum { BYTES = 256, WIDTHS = 24, WIDEST = 16, NO_MORE = 7, LEAST_RUN = 2, FULL_RUN = 9 };

typedef struct {
    size_t count;
    unsigned widths[BYTES];
    struct {
        uint16_t symbol;
        uint8_t width;
    } table[1 << WIDEST]; /* for the next bits, as many as the widest code has */
    unsigned widest;
} Code;

static void code_finish(Code *code, unsigned widest)
{
    code->widest = widest;
    uint32_t start = 0;
    for (unsigned width = widest; width; width--) {
        for (size_t i = 0; i < code->count; i++) {
            if (code->widths[i] != width) {
                continue;
            }
            const uint32_t span = 1u << (widest - width), first = start++ * span;
            NEED(first + span <= 1u << widest, "a Huffman code of the disc is damaged");
            for (uint32_t at = first; at < first + span; at++) {
                code->table[at].symbol = (uint16_t)i;
                code->table[at].width = (uint8_t)width;
            }
        }
        NEED(width == 1 || start % 2 == 0, "a Huffman code of the disc is damaged");
        start /= 2;
    }
}

static unsigned decode(HighBits *bits, const Code *code)
{
    uint32_t ahead = 0;
    for (unsigned i = 0; i < 3; i++) {
        const size_t at = bits->at / 8 + i;
        ahead = ahead << 8 | (at < bits->data.size ? bits->data.data[at] : 0);
    }
    ahead = ahead >> (24 - bits->at % 8 - code->widest) & ((1u << code->widest) - 1);
    NEED(code->table[ahead].width, "the Huffman stream holds an unknown code");
    bits->at += code->table[ahead].width;
    NEED(bits->at <= 8 * bits->data.size, "the Huffman stream ends early");
    return code->table[ahead].symbol;
}

/* The widths of the small code. Its first one stands alone, then a run without codes, and 7 ends the list. */
static void read_small(HighBits *bits, Code *code)
{
    code->count = WIDTHS;
    code->widths[0] = high_bits(bits, 3);
    size_t start = high_bits(bits, 3) + 1;
    for (size_t i = start; i < WIDTHS; i++) {
        const unsigned width = high_bits(bits, 3);
        if (width == NO_MORE) {
            break;
        }
        code->widths[i] = width;
    }
    code_finish(code, 6);
}

void huffman_unpack(Bytes in, uint8_t *out, size_t size)
{
    static Code small, code;
    memset(&small, 0, sizeof small);
    memset(&code, 0, sizeof code);
    HighBits bits = {.data = in};
    read_small(&bits, &small);
    code.count = BYTES;
    unsigned last = 0;
    for (size_t at = 0; at < BYTES;) {
        const unsigned value = decode(&bits, &small);
        if (value) {
            last = value - 1;
            NEED(last <= WIDEST, "a Huffman code of the disc is damaged");
            code.widths[at++] = last;
            continue;
        }
        size_t run = high_bits(&bits, 3) + LEAST_RUN;
        run += run == FULL_RUN ? high_bits(&bits, 8) : 0; /* as many bits as BYTES - 9 has */
        for (; run && at < BYTES; run--) {
            code.widths[at++] = last;
        }
    }
    code_finish(&code, WIDEST);
    for (size_t at = 0; at < size; at++) {
        out[at] = (uint8_t)decode(&bits, &code);
    }
}
