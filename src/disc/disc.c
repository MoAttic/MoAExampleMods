#include "disc/disc.h"

#include <stdlib.h>

#include "core/progress.h"
#include "core/sha256.h"
#include "core/system.h"
#include "disc/codec.h"

enum {
    HEADER = 124,
    FRAME = 2448, /* bytes of a sector with its subcode */
    STORED = 2352,
    SUBCODE = 96,
    CACHED = 64, /* hunks */
    CODES = 16,
    LONGEST = 8, /* bits of a code of the map */
};
/* The kinds of a hunk. 0 to 3 name one of the codecs of the header. */
enum { RAW = 4, SAME = 5, FEW_MORE = 7, MANY_MORE = 8, SAME_AGAIN = 9, SAME_NEXT = 10 };

typedef struct {
    unsigned kind, crc;
    size_t length;
    uint64_t offset; /* in the file, or the number of the hunk that it repeats */
} Hunk;

struct Disc {
    FILE *file;
    const char *name;
    uint64_t size;
    Disc *other; /* that was opened before */
    char codecs[4][5];
    uint8_t sha1[20];
    uint64_t logical;
    size_t hunk_bytes, frames; /* frames of the data track */
    Hunk *map;
    size_t hunks;
    struct {
        size_t hunk; /* plus one */
        uint8_t *data;
    } cache[CACHED];
    size_t next;
    uint8_t *packed, *sectors, *subcode;
    struct {
        DiscFile *items;
        size_t count, room;
    } files;
};

static Disc *opened;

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

static void read_at(Disc *disc, uint64_t offset, uint8_t *out, size_t size)
{
    file_seek(disc->file, offset);
    NEED(fread(out, 1, size, disc->file) == size, "the disc image ends early");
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

static void read_map(Disc *disc, uint64_t at)
{
    uint8_t head[16];
    read_at(disc, at, head, sizeof head);
    Bytes top = {head, sizeof head};
    size_t size = be32(top, 0);
    NEED(size <= 1u << 28, "the map of the disc image is too large");
    uint8_t *packed = mem(size, 1);
    read_at(disc, at + sizeof head, packed, size);
    HighBits bits = {.data = {packed, size}};
    MapCode code = read_code(&bits);
    disc->map = mem(disc->hunks, sizeof *disc->map);
    unsigned last = 0;
    for (size_t i = 0; i < disc->hunks;) {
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
        for (; again && i < disc->hunks; again--) {
            disc->map[i++].kind = last;
        }
    }
    uint64_t offset = (uint64_t)be16(top, 4) << 32 | be32(top, 6), same = 0;
    Buffer plain = {0};
    for (size_t i = 0; i < disc->hunks; i++) {
        Hunk *hunk = &disc->map[i];
        if (hunk->kind <= RAW) {
            hunk->length = hunk->kind == RAW ? disc->hunk_bytes : high_bits(&bits, head[12]);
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

/* Finds the one data track in the list of facts of the image. */
static size_t read_track(Disc *disc, uint64_t at)
{
    size_t frames = 0;
    while (at) {
        uint8_t head[16];
        read_at(disc, at, head, sizeof head);
        Bytes top = {head, sizeof head};
        size_t size = be32(top, 4) & 0xFFFFFF;
        if (!memcmp(head, "CHT2", 4)) {
            char *facts = mem(size + 1, 1);
            read_at(disc, at + sizeof head, (uint8_t *)facts, size);
            const char *count = strstr(facts, "FRAMES:");
            NEED(!frames && count && strstr(facts, "TYPE:MODE1 ") && strstr(facts, "PREGAP:0"),
                 "the disc image does not hold one plain data track");
            frames = strtoull(count + strlen("FRAMES:"), nullptr, 10);
        }
        uint64_t after = be64(top, 8);
        NEED(!after || after > at, "the facts of the disc image form a loop");
        at = after;
    }
    NEED(frames, "the disc image does not hold one plain data track");
    return frames;
}

static void unpack_hunk(Disc *disc, const char *codec, Bytes data, uint8_t *out)
{
    size_t frames = disc->hunk_bytes / FRAME, used;
    if (!strcmp(codec, "cdfl")) {
        used = flac_unpack(data, disc->sectors, frames * STORED);
    } else {
        bool lzma = !strcmp(codec, "cdlz");
        NEED(lzma || !strcmp(codec, "cdzl"), "the codec %s is not read here", codec);
        size_t flags = (frames + 7) / 8, width = disc->hunk_bytes < 1 << 16 ? 2 : 3, size = 0;
        NEED(all_zero(cut(data, 0, flags)), "a sector of the plain track lacks its parity");
        for (size_t i = 0; i < width; i++) {
            size = size << 8 | u8(data, flags + i);
        }
        used = flags + width + size;
        (lzma ? lzma_unpack : deflate_unpack)(cut(data, flags + width, used), disc->sectors, frames * STORED);
    }
    deflate_unpack(cut(data, used, data.size), disc->subcode, frames * SUBCODE);
    for (size_t i = 0; i < frames; i++) {
        memcpy(out + i * FRAME, disc->sectors + i * STORED, STORED);
        memcpy(out + i * FRAME + STORED, disc->subcode + i * SUBCODE, SUBCODE);
    }
}

/* The bytes of a hunk, which stay until 63 others were read. */
static const uint8_t *read_hunk(Disc *disc, size_t number)
{
    NEED(number < disc->hunks, "the disc has no hunk %zu", number);
    while (disc->map[number].kind == SAME) {
        number = (size_t)disc->map[number].offset;
    }
    for (size_t i = 0; i < CACHED; i++) {
        if (disc->cache[i].hunk == number + 1) {
            return disc->cache[i].data;
        }
    }
    const Hunk *hunk = &disc->map[number];
    size_t slot = disc->next;
    uint8_t *out = disc->cache[slot].data;
    disc->next = (slot + 1) % CACHED;
    disc->cache[slot].hunk = 0;
    NEED(hunk->length <= 2 * disc->hunk_bytes, "hunk %zu of the disc is too long", number);
    if (hunk->kind == RAW) {
        read_at(disc, hunk->offset, out, disc->hunk_bytes);
    } else {
        read_at(disc, hunk->offset, disc->packed, hunk->length);
        unpack_hunk(disc, disc->codecs[hunk->kind], (Bytes){disc->packed, hunk->length}, out);
    }
    NEED(disc_crc((Bytes){out, disc->hunk_bytes}) == hunk->crc, "hunk %zu of the disc does not match its check", number);
    disc->cache[slot].hunk = number + 1;
    return out;
}

static void read_sectors(Disc *disc, size_t first, size_t skip, uint8_t *out, size_t size)
{
    size_t each = disc->hunk_bytes / FRAME;
    for (size_t done = 0; done < size; first++, skip = 0) {
        NEED(first < disc->frames, "sector %zu leaves the track of %zu", first, disc->frames);
        size_t take = DISC_SECTOR - skip < size - done ? DISC_SECTOR - skip : size - done;
        memcpy(out + done, read_hunk(disc, first / each) + first % each * FRAME + skip, take);
        done += take;
    }
}

/* Adds the files of a folder. Its folders are read after them. */
static void read_folder(Disc *disc, const char *folder, uint32_t sector, uint32_t size, int depth)
{
    NEED(depth < 16 && size <= 1u << 20, "the folders of the disc form a loop");
    uint8_t *data = mem(size, 1);
    read_sectors(disc, sector, 0, data, size);
    Bytes all = {data, size};
    for (size_t at = 0; at < size;) {
        size_t length = data[at];
        if (!length) { /* records never cross a sector, so the rest of this one is empty */
            at = (at / DISC_SECTOR + 1) * DISC_SECTOR;
            continue;
        }
        Bytes record = cut(all, at, at + length);
        size_t name_size = u8(record, 32);
        NEED(length >= 34 && 33 + name_size <= length, "a folder record of the disc is damaged");
        NEED(!(u8(record, 25) & 0x80) && !u8(record, 26) && !u8(record, 27), "a file of several extents is not read here");
        at += length;
        if (name_size == 1 && record.data[33] <= 1) {
            continue;
        }
        char *path = mem(strlen(folder) + name_size + 2, 1);
        size_t start = strlen(folder);
        memcpy(path, folder, start);
        memcpy(path + start, record.data + 33, name_size);
        path[start + strcspn(path + start, ";")] = '\0';
        size_t end = strlen(path);
        while (end > start && path[end - 1] == '.') {
            path[--end] = '\0';
        }
        uint32_t first = le32(record, 2), bytes = le32(record, 10);
        if (u8(record, 25) & 2) {
            path[end] = '/';
            read_folder(disc, path, first, bytes, depth + 1);
        } else {
            PUSH(&disc->files, (DiscFile){path, first, bytes});
        }
    }
}

Disc *disc_open(const char *path)
{
    Disc *out = mem(1, sizeof *out);
    uint8_t header[HEADER];
    FileFacts held;
    NEED(file_facts(path, &held), "%s: there is no such file", path);
    out->file = file_open(path, FILE_TO_READ);
    out->name = text("%s", path_name(path));
    out->size = held.size;
    out->other = opened;
    opened = out;
    read_at(out, 0, header, sizeof header);
    Bytes head = {header, sizeof header};
    NEED(!memcmp(header, "MComprHD", 8) && be32(head, 8) == HEADER && be32(head, 12) == 5, "the file is no CHD of version 5");
    for (size_t i = 0; i < 4; i++) {
        memcpy(out->codecs[i], header + 16 + 4 * i, 4);
    }
    out->logical = be64(head, 32);
    out->hunk_bytes = be32(head, 56);
    memcpy(out->sha1, header + 64, sizeof out->sha1);
    NEED(be32(head, 60) == FRAME && out->hunk_bytes && out->hunk_bytes % FRAME == 0 && out->hunk_bytes <= 1u << 20 &&
             all_zero(cut(head, 104, HEADER)),
         "the CHD is no CD image without a parent");
    out->frames = read_track(out, be64(head, 48));
    NEED(out->frames <= out->logical / FRAME, "the track is longer than the disc image");
    out->hunks = (size_t)((out->logical + out->hunk_bytes - 1) / out->hunk_bytes);
    read_map(out, be64(head, 40));
    size_t frames = out->hunk_bytes / FRAME;
    out->packed = mem(2, out->hunk_bytes);
    out->sectors = mem(frames, STORED);
    out->subcode = mem(frames, SUBCODE);
    for (size_t i = 0; i < CACHED; i++) {
        out->cache[i].data = mem(1, out->hunk_bytes);
    }
    uint8_t volume[DISC_SECTOR];
    read_sectors(out, 16, 0, volume, sizeof volume);
    Bytes facts = {volume, sizeof volume};
    NEED(!memcmp(volume, "\1CD001\1", 7) && le16(facts, 128) == DISC_SECTOR, "sector 16 of the disc is no ISO 9660 volume");
    read_folder(out, "", le32(facts, 158), le32(facts, 166), 0);
    return out;
}

void disc_close(Disc *disc)
{
    fclose(disc->file);
    disc->file = nullptr;
    for (Disc **at = &opened; *at; at = &(*at)->other) {
        if (*at == disc) {
            *at = disc->other;
            return;
        }
    }
}

void disc_close_all(void)
{
    while (opened) {
        disc_close(opened);
    }
}

const char *disc_verify(Disc *disc)
{
    Sha1 whole;
    Sha256 track;
    uint8_t made[20], digest[32];
    size_t each = disc->hunk_bytes / FRAME, frames = disc->frames;
    uint64_t left = disc->logical;
    sha1_start(&whole);
    sha256_start(&track);
    for (size_t i = 0; i < disc->hunks; i++) {
        const uint8_t *data = read_hunk(disc, i);
        if (i % 256 == 0) {
            tell(MOA_MODS_CHECKING, disc->name, i, disc->hunks);
        }
        size_t size = left < disc->hunk_bytes ? (size_t)left : disc->hunk_bytes;
        sha1_add(&whole, data, size);
        left -= size;
        for (size_t f = 0; f < each && frames; f++, frames--) {
            sha256_add(&track, data + f * FRAME, DISC_SECTOR);
        }
    }
    sha1_end(&whole, made);
    NEED(!memcmp(made, disc->sha1, sizeof made), "the disc image does not match its own SHA-1");
    sha256_end(&track, digest);
    return hex_text(digest);
}

const char *disc_digest(Disc *disc, uint64_t *size)
{
    static uint8_t part[1 << 20];
    Sha256 hash;
    uint8_t digest[32];
    sha256_start(&hash);
    file_seek(disc->file, 0);
    for (size_t held; (held = fread(part, 1, sizeof part, disc->file)) > 0;) {
        sha256_add(&hash, part, held);
        tell(MOA_MODS_READING, disc->name, hash.length >> 20, disc->size >> 20);
    }
    NEED(!ferror(disc->file), "the disc image cannot be read to its end");
    *size = hash.length;
    sha256_end(&hash, digest);
    return hex_text(digest);
}

const DiscFile *disc_find(const Disc *disc, const char *path)
{
    for (size_t i = 0; i < disc->files.count; i++) {
        if (!strcmp(disc->files.items[i].path, path)) {
            return &disc->files.items[i];
        }
    }
    return nullptr;
}

Bytes disc_read(Disc *disc, const char *path, size_t start, size_t end)
{
    const DiscFile *file = disc_find(disc, path);
    NEED(file, "the disc has no file %s", path);
    NEED(start <= end && end <= file->size, "%#zx to %#zx leaves %s of %u bytes", start, end, path, file->size);
    uint8_t *out = mem(end - start, 1);
    read_sectors(disc, file->sector + start / DISC_SECTOR, start % DISC_SECTOR, out, end - start);
    return (Bytes){out, end - start};
}

Bytes disc_read_file(Disc *disc, const char *path)
{
    const DiscFile *file = disc_find(disc, path);
    NEED(file, "the disc has no file %s", path);
    return disc_read(disc, path, 0, file->size);
}
