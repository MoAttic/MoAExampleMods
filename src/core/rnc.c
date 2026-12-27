/* The header is 18 bytes, big endian: RNC, the method, the unpacked and packed size, the CRC of the unpacked bytes, the CRC of
 * the packed bytes, a leeway byte and a chunk count. Flag bits and raw bytes share one stream. A flag word is loaded when its
 * first bit is needed, and raw bytes follow the last loaded word. */
#include "core/sets.h"

enum { HEADER = 18, LARGEST = 64 << 20, WIDEST = 16, SYMBOLS = 32 };

/* Method 1 reads 16 bit little endian words from the low bit. Method 2 reads bytes from the high bit. */
typedef struct {
    Bytes data;
    size_t at;
    unsigned word, left;
    bool low_first;
} Stream;

typedef struct {
    unsigned width[SYMBOLS], code[SYMBOLS], count;
} Codes;

unsigned rnc_crc(Bytes data)
{
    unsigned crc = 0;
    for (size_t i = 0; i < data.size; i++) {
        crc ^= data.data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = crc >> 1 ^ (crc & 1 ? 0xA001 : 0);
        }
    }
    return crc;
}

static Bytes raw(Stream *s, size_t count)
{
    NEED(count <= s->data.size - s->at, "the packed stream ends early");
    s->at += count;
    return cut(s->data, s->at - count, s->at);
}

static unsigned bit(Stream *s)
{
    if (!s->left) {
        s->word = raw(s, 1).data[0];
        s->left = 8;
        if (s->low_first) {
            s->word |= s->at < s->data.size ? (unsigned)s->data.data[s->at] << 8 : 0;
            s->at += s->at < s->data.size;
            s->left = 16;
        }
    }
    s->left--;
    if (!s->low_first) {
        return s->word >> s->left & 1;
    }
    unsigned value = s->word & 1;
    s->word >>= 1;
    return value;
}

static unsigned bits(Stream *s, unsigned count)
{
    unsigned value = 0;
    for (unsigned i = 0; i < count; i++) {
        value = s->low_first ? value | bit(s) << i : value << 1 | bit(s);
    }
    return value;
}

static void copy(Buffer *out, size_t distance, size_t length)
{
    NEED(distance >= 1 && distance <= out->size, "a match reaches %zu bytes back and %zu are written", distance, out->size);
    while (length--) {
        put_u8(out, out->data[out->size - distance]);
    }
}

/* A canonical prefix code. */
static Codes read_codes(Stream *s)
{
    Codes out = {.count = bits(s, 5)};
    for (unsigned i = 0; i < out.count; i++) {
        out.width[i] = bits(s, 4);
    }
    unsigned code = 0;
    for (unsigned width = 1; width <= WIDEST; width++) {
        for (unsigned i = 0; i < out.count; i++) {
            if (out.width[i] == width) {
                out.code[i] = code++;
            }
        }
        code <<= 1;
    }
    return out;
}

static size_t number(const Codes *codes, Stream *s)
{
    unsigned code = 0;
    for (unsigned width = 1; width <= WIDEST; width++) {
        code = code << 1 | bit(s);
        for (unsigned i = 0; i < codes->count; i++) {
            if (codes->width[i] == width && codes->code[i] == code) {
                return i < 2 ? i : (size_t)1 << (i - 1) | bits(s, i - 1);
            }
        }
    }
    fail("no code matches the bits");
}

static void method1(Stream *s, Buffer *out, size_t size)
{
    while (out->size < size) {
        Codes runs = read_codes(s), distances = read_codes(s), lengths = read_codes(s);
        for (unsigned pair = bits(s, 16); pair-- > 0;) {
            put_bytes(out, raw(s, number(&runs, s)));
            if (pair) {
                size_t distance = number(&distances, s) + 1;
                copy(out, distance, number(&lengths, s) + 2);
            }
            NEED(out->size <= size, "the unpacked bytes fail their size or checksum");
        }
    }
}

/* The high byte of a match distance. */
static unsigned far(Stream *s)
{
    if (!bit(s)) {
        return 0;
    }
    unsigned high = bit(s);
    if (bit(s)) {
        high = high << 1 | bit(s) | 4;
        return bit(s) ? high : high << 1 | bit(s);
    }
    return high ? high : 2 | bit(s);
}

static void method2(Stream *s, Buffer *out, size_t size)
{
    while (out->size < size) {
        if (!bit(s)) {
            put_bytes(out, raw(s, 1));
            continue;
        }
        unsigned high = 0, length;
        if (!bit(s)) {
            length = 4 + bit(s);
            if (bit(s)) {
                length = (length - 1) * 2 + bit(s);
                if (length == 9) {
                    put_bytes(out, raw(s, bits(s, 4) * 4 + 12));
                    continue;
                }
            }
            high = far(s);
        } else if (!bit(s)) {
            length = 2;
        } else {
            length = 3;
            if (bit(s)) {
                length = raw(s, 1).data[0] + 8u;
                if (length == 8) {
                    if (bit(s)) {
                        continue;
                    }
                    break;
                }
            }
            high = far(s);
        }
        copy(out, (high << 8 | raw(s, 1).data[0]) + 1, length);
    }
}

Bytes rnc_unpack(Bytes block)
{
    NEED(block.size >= HEADER && !memcmp(block.data, "RNC", 3) && (block.data[3] == 1 || block.data[3] == 2),
         "the bytes are no RNC block of method 1 or 2");
    size_t size = be32(block, 4), packed = be32(block, 8);
    NEED(size <= LARGEST && packed <= block.size - HEADER, "the sizes of the RNC header do not fit");
    Stream s = {.data = cut(block, HEADER, HEADER + packed), .low_first = block.data[3] == 1};
    NEED(rnc_crc(s.data) == be16(block, 14), "the packed bytes fail their checksum");
    Buffer out = {0};
    (void)bits(&s, 2);
    (s.low_first ? method1 : method2)(&s, &out, size);
    NEED(out.size == size && rnc_crc(bytes_of(&out)) == be16(block, 12), "the unpacked bytes fail their size or checksum");
    return bytes_of(&out);
}
