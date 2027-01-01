/* A MAME CHD of version 5 without a parent, of one plain data track of a CD or of a DVD.
 *
 * Every hunk is checked against its CRC in the map, and the whole image against the SHA-1 of the header. */
#include "core/sha256.h"
#include "disc/codec.h"
#include "disc/disc.h"

enum {
    HEADER = 124,
    FRAME = 2448, /* bytes of a sector of a CD with its subcode */
    STORED = 2352,
    SUBCODE = 96,
    CODES = 16,
    LONGEST = 8, /* bits of a code of the map */
    HUNK_MOST = 1 << 20,
};
/* The kinds of a hunk. 0 to 3 name one of the codecs of the header. */
enum { RAW = 4, SAME = 5, FEW_MORE = 7, MANY_MORE = 8, SAME_AGAIN = 9, SAME_NEXT = 10 };
static const char MARK[] = "MComprHD";

typedef struct {
    unsigned kind, crc;
    size_t length;
    uint64_t offset; /* in the file, or the number of the hunk that it repeats */
} Hunk;

typedef struct {
    char codecs[4][5];
    uint8_t sha1[20];
    uint64_t logical;
    size_t hunk_bytes, unit; /* bytes of a hunk and of a sector in it */
    Hunk *map;
    size_t hunks;
    uint8_t *packed, *sectors, *subcode, *plain;
} Chd;

unsigned disc_crc(Bytes data)
{
    unsigned crc = 0xFFFF;
    for (size_t i = 0; i < data.size; i++) {
        unsigned x = (crc >> 8 ^ data.data[i]) & 0xFF;
        x ^= x >> 4;
        crc = (crc << 8 ^ x << 12 ^ x << 5 ^ x) & 0xFFFF;
    }
    return crc;
}

static uint64_t be64(Bytes data, size_t at) { return (uint64_t)be32(data, at) << 32 | be32(data, at + 4); }

/* The kinds of the map as a prefix code: for each of 256 leading bytes the kind and the bits of its code. */
typedef struct {
    uint8_t kind[1 << LONGEST], width[1 << LONGEST];
} MapCode;

static MapCode read_code(HighBits *bits)
{
    unsigned widths[CODES], count = 0, start = 0;
    while (count < CODES) {
        unsigned width = high_bits(bits, 4), again = 1;
        if (width == 1) {
            width = high_bits(bits, 4);
            again = width == 1 ? 1 : high_bits(bits, 4) + 3;
        }
        NEED(width <= LONGEST && again <= CODES - count, "the code of the disc map is damaged");
        while (again--) {
            widths[count++] = width;
        }
    }
    MapCode out = {0};
    for (unsigned width = LONGEST; width; width--) {
        for (unsigned kind = 0; kind < CODES; kind++) {
            if (widths[kind] != width) {
                continue;
            }
            unsigned span = 1u << (LONGEST - width), first = start++ * span;
            NEED(first + span <= sizeof out.kind, "the code of the disc map is damaged");
            memset(out.kind + first, (int)kind, span);
            memset(out.width + first, (int)width, span);
        }
        NEED(width == 1 || start % 2 == 0, "the code of the disc map is damaged");
        start /= 2;
    }
    return out;
}

static unsigned next_kind(HighBits *bits, const MapCode *code)
{
    unsigned lead = 0;
    for (size_t i = 0; i < LONGEST; i++) {
        size_t at = bits->at + i;
        lead = lead << 1 | (at < 8 * bits->data.size ? bits->data.data[at / 8] >> (7 - at % 8) & 1u : 0);
    }
    NEED(code->width[lead], "the disc map holds an unknown code");
    (void)high_bits(bits, code->width[lead]);
    return code->kind[lead];
}

static void read_map(Store *store, Chd *chd, uint64_t at)
{
    uint8_t head[16];
    store_read(store, at, head, sizeof head);
    Bytes top = {head, sizeof head};
    size_t size = be32(top, 0);
    NEED(size <= 1u << 28, "the map of the disc image is too large");
    uint8_t *packed = mem(size, 1);
    store_read(store, at + sizeof head, packed, size);
    HighBits bits = {.data = {packed, size}};
    MapCode code = read_code(&bits);
    chd->map = mem(chd->hunks, sizeof *chd->map);
    unsigned last = 0;
    for (size_t i = 0; i < chd->hunks;) {
        unsigned kind = next_kind(&bits, &code);
        size_t again = 1;
        if (kind == FEW_MORE) {
            again = 3 + next_kind(&bits, &code);
        } else if (kind == MANY_MORE) {
            unsigned high = next_kind(&bits, &code);
            again = 19 + (high << 4) + next_kind(&bits, &code);
        } else {
            last = kind;
        }
        for (; again && i < chd->hunks; again--) {
            chd->map[i++].kind = last;
        }
    }
    uint64_t offset = (uint64_t)be16(top, 4) << 32 | be32(top, 6), same = 0;
    Buffer plain = {0};
    for (size_t i = 0; i < chd->hunks; i++) {
        Hunk *hunk = &chd->map[i];
        if (hunk->kind <= RAW) {
            hunk->length = hunk->kind == RAW ? chd->hunk_bytes : high_bits(&bits, head[12]);
            hunk->crc = high_bits(&bits, 16);
            hunk->offset = offset;
            offset += hunk->length;
        } else {
            NEED(hunk->kind == SAME || hunk->kind == SAME_AGAIN || hunk->kind == SAME_NEXT,
                 "the disc map has the kind %u, which needs a parent file", hunk->kind);
            same = hunk->kind == SAME ? high_bits(&bits, head[13]) : same + (hunk->kind == SAME_NEXT);
            hunk->kind = SAME;
            hunk->offset = same;
            NEED(same < i, "hunk %zu of the disc repeats a later one", i);
        }
        put_u8(&plain, hunk->kind);
        put_u8(&plain, (unsigned)(hunk->length >> 16));
        put_be16(&plain, (unsigned)hunk->length & 0xFFFF);
        put_be16(&plain, (unsigned)(hunk->offset >> 32));
        put_be32(&plain, (uint32_t)hunk->offset);
        put_be16(&plain, hunk->crc);
    }
    NEED(disc_crc(bytes_of(&plain)) == be16(top, 10), "the disc map does not match its check");
}

/* Finds the one data track of a CD in the list of facts of the image. */
static size_t read_track(Store *store, uint64_t at)
{
    size_t frames = 0;
    while (at) {
        uint8_t head[16];
        store_read(store, at, head, sizeof head);
        Bytes top = {head, sizeof head};
        size_t size = be32(top, 4) & 0xFFFFFF;
        if (!memcmp(head, "CHT2", 4)) {
            const Bytes raw = store_bytes(store, at + sizeof head, size);
            const char *facts = text("%.*s", (int)size, (const char *)raw.data), *count = strstr(facts, "FRAMES:");
            NEED(!frames && count && strstr(facts, "TYPE:MODE1 ") && strstr(facts, "PREGAP:0"),
                 "the disc image does not hold one plain data track");
            for (count += strlen("FRAMES:"); *count >= '0' && *count <= '9'; count++) {
                frames = 10 * frames + (size_t)(*count - '0');
            }
        }
        uint64_t after = be64(top, 8);
        NEED(!after || after > at, "the facts of the disc image form a loop");
        at = after;
    }
    NEED(frames, "the disc image does not hold one plain data track");
    return frames;
}

static void unpack_cd(const Chd *chd, const char *codec, Bytes data, uint8_t *out)
{
    size_t frames = chd->hunk_bytes / FRAME, used;
    if (!strcmp(codec, "cdfl")) {
        used = flac_unpack(data, chd->sectors, frames * STORED);
    } else {
        bool lzma = !strcmp(codec, "cdlz");
        NEED(lzma || !strcmp(codec, "cdzl"), "the codec %s of the CHD is not read here. Make an ISO of the disc", codec);
        size_t flags = (frames + 7) / 8, width = chd->hunk_bytes < 1 << 16 ? 2 : 3, size = 0;
        NEED(all_zero(cut(data, 0, flags)), "a sector of the plain track lacks its parity");
        for (size_t i = 0; i < width; i++) {
            size = size << 8 | u8(data, flags + i);
        }
        used = flags + width + size;
        (lzma ? lzma_unpack : deflate_unpack)(cut(data, flags + width, used), chd->sectors, frames * STORED);
    }
    deflate_unpack(cut(data, used, data.size), chd->subcode, frames * SUBCODE);
    for (size_t i = 0; i < frames; i++) {
        memcpy(out + i * FRAME, chd->sectors + i * STORED, STORED);
        memcpy(out + i * FRAME + STORED, chd->subcode + i * SUBCODE, SUBCODE);
    }
}

/* A hunk of a DVD as samples of sound, whose first byte tells their byte order. */
static void unpack_samples(Bytes data, uint8_t *out, size_t size)
{
    const unsigned order = u8(data, 0);
    NEED(order == 'L' || order == 'B', "a hunk of the disc has samples in an unknown order");
    (void)flac_unpack(cut(data, 1, data.size), out, size);
    for (size_t i = 0; order == 'L' && i + 1 < size; i += 2) {
        const uint8_t high = out[i];
        out[i] = out[i + 1];
        out[i + 1] = high;
    }
}

static void unpack_dvd(const Chd *chd, const char *codec, Bytes data, uint8_t *out)
{
    static const struct {
        const char *codec;
        void (*unpack)(Bytes in, uint8_t *out, size_t size);
    } codecs[] = {{"lzma", lzma_unpack}, {"zlib", deflate_unpack}, {"huff", huffman_unpack}, {"flac", unpack_samples}};
    for (size_t i = 0; i < COUNT(codecs); i++) {
        if (!strcmp(codecs[i].codec, codec)) {
            codecs[i].unpack(data, out, chd->hunk_bytes);
            return;
        }
    }
    fail("the codec %s of the CHD is not read here. Make an ISO of the disc", codec);
}

/* The bytes of a hunk as the image counts them. */
static void read_hunk(Store *store, const Chd *chd, size_t number, uint8_t *out)
{
    NEED(number < chd->hunks, "the disc has no hunk %zu", number);
    while (chd->map[number].kind == SAME) {
        number = (size_t)chd->map[number].offset;
    }
    const Hunk *hunk = &chd->map[number];
    NEED(hunk->length <= 2 * chd->hunk_bytes, "hunk %zu of the disc is too long", number);
    if (hunk->kind == RAW) {
        store_read(store, hunk->offset, out, chd->hunk_bytes);
    } else {
        store_read(store, hunk->offset, chd->packed, hunk->length);
        (chd->unit == FRAME ? unpack_cd : unpack_dvd)(chd, chd->codecs[hunk->kind], (Bytes){chd->packed, hunk->length}, out);
    }
    NEED(disc_crc((Bytes){out, chd->hunk_bytes}) == hunk->crc, "hunk %zu of the disc does not match its check", number);
}

static bool fits(Store *store)
{
    uint8_t mark[sizeof MARK - 1];
    if (store_size(store) < HEADER) {
        return false;
    }
    store_read(store, 0, mark, sizeof mark);
    return !memcmp(mark, MARK, sizeof mark);
}

static void open_chd(Disc *disc)
{
    Store *store = disc->store;
    Chd *chd = mem(1, sizeof *chd);
    const Bytes head = store_bytes(store, 0, HEADER);
    NEED(be32(head, 8) == HEADER && be32(head, 12) == 5, "%s is no CHD of version 5", store_name(store));
    for (size_t i = 0; i < 4; i++) {
        memcpy(chd->codecs[i], head.data + 16 + 4 * i, 4);
    }
    chd->logical = be64(head, 32);
    chd->hunk_bytes = be32(head, 56);
    chd->unit = be32(head, 60);
    memcpy(chd->sha1, head.data + 64, sizeof chd->sha1);
    NEED((chd->unit == FRAME || chd->unit == DISC_SECTOR) && chd->hunk_bytes && chd->hunk_bytes % chd->unit == 0 &&
             chd->hunk_bytes <= HUNK_MOST && all_zero(cut(head, 104, HEADER)),
         "the CHD %s is no image of a disc without a parent", store_name(store));
    disc->sectors = chd->unit == FRAME ? read_track(store, be64(head, 48)) : (size_t)(chd->logical / DISC_SECTOR);
    NEED(disc->sectors <= chd->logical / chd->unit, "the track is longer than the disc image");
    chd->hunks = (size_t)((chd->logical + chd->hunk_bytes - 1) / chd->hunk_bytes);
    read_map(store, chd, be64(head, 40));
    disc->each = chd->hunk_bytes / chd->unit;
    chd->packed = mem(2, chd->hunk_bytes);
    chd->sectors = mem(disc->each, STORED);
    chd->subcode = mem(disc->each, SUBCODE);
    chd->plain = mem(1, chd->hunk_bytes);
    disc->state = chd;
}

static void take_sectors(const Chd *chd, size_t count, uint8_t *out)
{
    for (size_t i = 0; i < count; i++) {
        memcpy(out + i * DISC_SECTOR, chd->plain + i * chd->unit, DISC_SECTOR);
    }
}

static void read_chd(Disc *disc, size_t number, uint8_t *out)
{
    const Chd *chd = disc->state;
    read_hunk(disc->store, chd, number, chd->plain);
    take_sectors(chd, disc->each, out);
}

static void prove_chd(Disc *disc, void (*take)(void *context, Bytes sectors), void *context)
{
    const Chd *chd = disc->state;
    uint8_t *sectors = mem(disc->each, DISC_SECTOR), made[20];
    Sha1 whole;
    sha1_start(&whole);
    uint64_t left = chd->logical;
    for (size_t i = 0; i < chd->hunks; i++) {
        read_hunk(disc->store, chd, i, chd->plain);
        const size_t size = left < chd->hunk_bytes ? (size_t)left : chd->hunk_bytes;
        sha1_add(&whole, chd->plain, size);
        left -= size;
        take_sectors(chd, disc->each, sectors);
        take(context, (Bytes){sectors, disc->each * DISC_SECTOR});
    }
    sha1_end(&whole, made);
    NEED(!memcmp(made, chd->sha1, sizeof made), "the disc image does not match its own SHA-1");
}

const DiscFormat disc_chd = {.fits = fits, .open = open_chd, .block = read_chd, .prove = prove_chd};
