#include "disc/codec.h"

#include "shimmy/payload.h"

uint32_t high_bits(HighBits *bits, unsigned count)
{
    NEED(count <= 32 && bits->at + count <= 8 * bits->data.size, "the bit stream ends early");
    uint64_t out = 0;
    while (count) {
        unsigned left = 8 - bits->at % 8, take = count < left ? count : left;
        out = out << take | (bits->data.data[bits->at / 8] >> (left - take) & ((1u << take) - 1));
        bits->at += take;
        count -= take;
    }
    return (uint32_t)out;
}

int32_t high_signed(HighBits *bits, unsigned count)
{
    if (!count) {
        return 0;
    }
    uint32_t value = high_bits(bits, count), sign = 1u << (count - 1);
    return (int32_t)((value ^ sign) - sign);
}

void deflate_unpack(Bytes in, uint8_t *out, size_t size)
{
    size_t made;
    NEED(shimmy_inflate_raw(in.data, in.size, nullptr, out, size, &made) && made == size, "a deflate stream does not give %zu bytes",
         size);
}

static uint32_t turn(uint32_t value, unsigned bits) { return value << bits | value >> (32 - bits); }

static void mix(uint32_t state[static 5], const uint8_t *block)
{
    static const uint32_t added[4] = {0x5A827999, 0x6ED9EBA1, 0x8F1BBCDC, 0xCA62C1D6};
    uint32_t w[80];
    for (size_t i = 0; i < 16; i++) {
        w[i] = be32((Bytes){block, 64}, 4 * i);
    }
    for (int i = 16; i < 80; i++) {
        w[i] = turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    }
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f = i < 20 ? (b & c) | (~b & d) : i >= 40 && i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
        uint32_t next = turn(a, 5) + f + e + added[i / 20] + w[i];
        e = d;
        d = c;
        c = turn(b, 30);
        b = a;
        a = next;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

void sha1_start(Sha1 *hash) { *hash = (Sha1){.state = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}}; }

void sha1_add(Sha1 *hash, const uint8_t *data, size_t size)
{
    size_t held = hash->length % 64;
    hash->length += size;
    while (size) {
        size_t take = 64 - held < size ? 64 - held : size;
        memcpy(hash->block + held, data, take);
        held += take;
        data += take;
        size -= take;
        if (held == 64) {
            mix(hash->state, hash->block);
            held = 0;
        }
    }
}

void sha1_end(Sha1 *hash, uint8_t out[static 20])
{
    uint64_t bits = 8 * hash->length;
    uint8_t tail[72] = {0x80};
    size_t gap = 64 - (hash->length + 8) % 64;
    for (size_t i = 0; i < 8; i++) {
        tail[gap + i] = (uint8_t)(bits >> (56 - 8 * i));
    }
    sha1_add(hash, tail, gap + 8);
    for (size_t i = 0; i < 20; i++) {
        out[i] = (uint8_t)(hash->state[i / 4] >> (24 - 8 * (i % 4)));
    }
}
