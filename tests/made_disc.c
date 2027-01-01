#include "made_disc.h"

#include "core/deflate.h"
#include "disc/codec.h"
#include "disc/disc.h"

enum { LABEL = 16, TOP = 18, DATA = 19, HELLO = 20, NOISE = 21, RECORD = 34, FOLDER = 2 };

static void set_le32(uint8_t *at, uint32_t value)
{
    for (size_t i = 0; i < 4; i++) {
        at[i] = (uint8_t)(value >> (8 * i));
    }
}

/* Writes a record of a folder and answers the place behind it. */
static size_t add_record(uint8_t *sector, size_t at, const char *name, size_t name_size, uint32_t first, uint32_t size, int flags)
{
    uint8_t *record = sector + at;
    const size_t length = (RECORD + name_size + 1) / 2 * 2;
    record[0] = (uint8_t)length;
    set_le32(record + 2, first);
    set_le32(record + 10, size);
    record[25] = (uint8_t)flags;
    record[32] = (uint8_t)name_size;
    memcpy(record + 33, name, name_size);
    return at + length;
}

/* Writes the sector that describes a volume of some sectors, whose root folder lies at TOP. */
static void add_label(uint8_t *out, const char *volume, uint32_t sectors)
{
    uint8_t *label = out + LABEL * (size_t)DISC_SECTOR;
    memcpy(label, "\1CD001\1", 7);
    memset(label + 40, ' ', 32);
    memcpy(label + 40, volume, strlen(volume));
    set_le32(label + 80, sectors);
    label[129] = DISC_SECTOR >> 8;
    (void)add_record(label, 156, "", 1, TOP, DISC_SECTOR, FOLDER);
}

Bytes made_tree(const char *volume, const char *const *paths, size_t count)
{
    enum { SECTORS = 64, MOST = 32 }; /* each folder and each file takes one sector */
    uint8_t *out = mem(SECTORS, DISC_SECTOR);
    struct {
        const char *path; /* with its last / */
        uint32_t sector;
        size_t at; /* behind its last record */
    } folders[MOST] = {{"", TOP, 0}};
    size_t held = 1;
    uint32_t next = TOP + 1;
    add_label(out, volume, SECTORS);
    for (size_t i = 0; i < count; i++) {
        const char *path = paths[i], *rest = path;
        size_t in = 0;
        for (const char *slash; (slash = strchr(rest, '/')); rest = slash + 1) {
            const char *folder = text("%.*s", (int)(slash + 1 - path), path);
            size_t k = 0;
            while (k < held && strcmp(folders[k].path, folder) != 0) {
                k++;
            }
            if (k == held) {
                NEED(held < MOST, "the made disc has too many folders");
                folders[in].at = add_record(out + folders[in].sector * (size_t)DISC_SECTOR, folders[in].at, rest, (size_t)(slash - rest), next,
                                            DISC_SECTOR, FOLDER);
                folders[held].path = folder;
                folders[held++].sector = next++;
            }
            in = k;
        }
        NEED(next < SECTORS, "the made disc has too many files");
        const char *name = text("%s;1", rest);
        folders[in].at = add_record(out + folders[in].sector * (size_t)DISC_SECTOR, folders[in].at, name, strlen(name), next,
                                    (uint32_t)strlen(path), 0);
        memcpy(out + next++ * (size_t)DISC_SECTOR, path, strlen(path));
    }
    return (Bytes){out, SECTORS * (size_t)DISC_SECTOR};
}

Bytes made_iso(const char *volume, const char *hello)
{
    uint8_t *out = mem(MADE_SECTORS, DISC_SECTOR);
    add_label(out, volume, MADE_SECTORS);
    uint8_t *top = out + TOP * (size_t)DISC_SECTOR, *data = out + DATA * (size_t)DISC_SECTOR;
    size_t at = add_record(top, 0, "", 1, TOP, DISC_SECTOR, FOLDER);
    at = add_record(top, at, "\1", 1, TOP, DISC_SECTOR, FOLDER);
    at = add_record(top, at, "DATA", 4, DATA, DISC_SECTOR, FOLDER);
    (void)add_record(top, at, "NOISE.BIN;1", 11, NOISE, MADE_NOISE * DISC_SECTOR, 0);
    (void)add_record(data, 0, "HELLO.TXT;1", 11, HELLO, (uint32_t)strlen(hello), 0);
    memcpy(out + HELLO * (size_t)DISC_SECTOR, hello, strlen(hello));
    uint32_t state = 1;
    for (size_t i = 0; i < MADE_NOISE * (size_t)DISC_SECTOR; i++) {
        state = state * 1103515245 + 12345;
        out[NOISE * (size_t)DISC_SECTOR + i] = (uint8_t)(state >> 20 & 0x3F);
    }
    return (Bytes){out, MADE_SECTORS * (size_t)DISC_SECTOR};
}

Bytes made_bin(Bytes iso, size_t skip)
{
    enum { STRIDE = 2352 };
    const size_t sectors = iso.size / DISC_SECTOR;
    uint8_t *out = mem(sectors, STRIDE);
    for (size_t i = 0; i < sectors; i++) {
        memset(out + i * STRIDE, 0xA5, STRIDE);
        memcpy(out + i * STRIDE + skip, iso.data + i * DISC_SECTOR, DISC_SECTOR);
    }
    return (Bytes){out, sectors * STRIDE};
}

/* Writes bits from the high one on. */
typedef struct {
    Buffer out;
    size_t held;
} Bits;

static void add_bits(Bits *bits, uint64_t value, unsigned count)
{
    while (count--) {
        if (bits->held % 8 == 0) {
            put_u8(&bits->out, 0);
        }
        bits->out.data[bits->out.size - 1] |= (uint8_t)((value >> count & 1) << (7 - bits->held % 8));
        bits->held++;
    }
}

/* Every byte has a code of eight bits, which is the byte. */
static Bytes huffman_packed(Bytes plain)
{
    Bits bits = {0};
    static const uint8_t small[] = {1, 7, 0, 1, 7}; /* a code of one bit for 0 and for 9: the width 8 */
    for (size_t i = 0; i < COUNT(small); i++) {
        add_bits(&bits, small[i], 3);
    }
    add_bits(&bits, 1, 1);
    add_bits(&bits, 0, 1); /* 255 times the same again */
    add_bits(&bits, 7, 3);
    add_bits(&bits, 255 - 9, 8);
    for (size_t i = 0; i < plain.size; i++) {
        add_bits(&bits, plain.data[i], 8);
    }
    return bytes_of(&bits.out);
}

enum { HUNK = 2 * DISC_SECTOR, HEADER = 124, HEAD_OF_MAP = 16 };
enum { ZLIB = 0, HUFFMAN = 1, STORED = 4, SAME = 5 };

Bytes made_chd(Bytes iso)
{
    const size_t hunks = iso.size / HUNK;
    Buffer data = {0}, plain = {0};
    Bits kinds = {0}, facts = {0};
    size_t zeros = 0; /* plus one: the first hunk of nothing but zeros */
    for (size_t i = 0; i < hunks; i++) {
        const Bytes hunk = cut(iso, i * HUNK, (i + 1) * HUNK);
        const uint64_t offset = HEADER + data.size;
        const bool same = all_zero(hunk) && zeros;
        zeros = all_zero(hunk) && !zeros ? i + 1 : zeros;
        const unsigned kind = same ? SAME : i % 3 == 0 ? ZLIB : i % 3 == 1 ? HUFFMAN : STORED, crc = same ? 0 : disc_crc(hunk);
        const Bytes packed = kind == ZLIB ? deflate_write(hunk) : kind == HUFFMAN ? huffman_packed(hunk) : hunk;
        add_bits(&kinds, kind == ZLIB ? 0 : kind == HUFFMAN ? 1 : kind == STORED ? 2 : 3, 2);
        if (same) {
            add_bits(&facts, zeros - 1, 16);
        } else {
            add_bits(&facts, packed.size, kind == STORED ? 0 : 16);
            add_bits(&facts, crc, 16);
            put_bytes(&data, packed);
        }
        const size_t length = same ? 0 : packed.size;
        put_u8(&plain, kind);
        put_u8(&plain, (unsigned)(length >> 16));
        put_be16(&plain, (unsigned)length & 0xFFFF);
        put_be16(&plain, 0);
        put_be32(&plain, same ? (uint32_t)(zeros - 1) : (uint32_t)offset);
        put_be16(&plain, crc);
    }
    Bits map = {0};
    for (unsigned kind = 0; kind < 16; kind++) { /* a code of two bits for each kind that stands in the map */
        add_bits(&map, kind == ZLIB || kind == HUFFMAN || kind == STORED || kind == SAME ? 2 : 0, 4);
    }
    for (size_t i = 0; i < kinds.held + facts.held; i++) {
        const Bits *from = i < kinds.held ? &kinds : &facts;
        const size_t at = i < kinds.held ? i : i - kinds.held;
        add_bits(&map, from->out.data[at / 8] >> (7 - at % 8) & 1, 1);
    }
    uint8_t sha[20];
    Sha1 hash;
    sha1_start(&hash);
    sha1_add(&hash, iso.data, iso.size);
    sha1_end(&hash, sha);
    Buffer out = {0};
    put_text(&out, "MComprHD");
    put_be32(&out, HEADER);
    put_be32(&out, 5);
    put_text(&out, "zlibhuff");
    put_zeros(&out, 8);
    put_be32(&out, 0);
    put_be32(&out, (uint32_t)iso.size);
    put_be32(&out, 0);
    put_be32(&out, (uint32_t)(HEADER + data.size)); /* the map */
    put_zeros(&out, 8);                             /* no list of facts */
    put_be32(&out, HUNK);
    put_be32(&out, DISC_SECTOR);
    put(&out, sha, sizeof sha);
    put_zeros(&out, HEADER - out.size);
    put_bytes(&out, bytes_of(&data));
    put_be32(&out, (uint32_t)map.out.size);
    put_be16(&out, 0);
    put_be32(&out, HEADER);
    put_be16(&out, disc_crc(bytes_of(&plain)));
    put_u8(&out, 16);
    put_u8(&out, 16);
    put_be16(&out, 0);
    put_bytes(&out, bytes_of(&map.out));
    return bytes_of(&out);
}

static void put_le64(Buffer *out, uint64_t value)
{
    put_le32(out, (uint32_t)value);
    put_le32(out, (uint32_t)(value >> 32));
}

Bytes made_zip(const MadeFile *files, size_t count, bool far)
{
    Buffer out = {0}, list = {0};
    for (size_t i = 0; i < count; i++) {
        const Bytes data = files[i].data, packed = deflate_write(data);
        const uint32_t crc = crc32_add(0, data), start = (uint32_t)out.size;
        const unsigned name = (unsigned)strlen(files[i].name);
        put_le32(&out, 0x04034b50);
        put_le16(&out, 45);
        put_le16(&out, 0);
        put_le16(&out, 8);
        put_le32(&out, 0);
        put_le32(&out, crc);
        put_le32(&out, (uint32_t)packed.size);
        put_le32(&out, (uint32_t)data.size);
        put_le16(&out, name);
        put_le16(&out, 0);
        put_text(&out, files[i].name);
        put_bytes(&out, packed);
        put_le32(&list, 0x02014b50);
        put_le16(&list, 45);
        put_le16(&list, 45);
        put_le16(&list, 0);
        put_le16(&list, 8);
        put_le32(&list, 0);
        put_le32(&list, crc);
        put_le32(&list, far ? UINT32_MAX : (uint32_t)packed.size);
        put_le32(&list, far ? UINT32_MAX : (uint32_t)data.size);
        put_le16(&list, name);
        put_le16(&list, far ? 28 : 0);
        put_zeros(&list, 10);
        put_le32(&list, far ? UINT32_MAX : start);
        put_text(&list, files[i].name);
        if (far) {
            put_le16(&list, 1);
            put_le16(&list, 24);
            put_le64(&list, data.size);
            put_le64(&list, packed.size);
            put_le64(&list, start);
        }
    }
    const size_t at = out.size;
    put_bytes(&out, bytes_of(&list));
    if (far) {
        const size_t end = out.size;
        put_le32(&out, 0x06064b50);
        put_le64(&out, 44);
        put_le32(&out, 45 | 45 << 16);
        put_le64(&out, 0);
        put_le64(&out, count);
        put_le64(&out, count);
        put_le64(&out, list.size);
        put_le64(&out, at);
        put_le32(&out, 0x07064b50);
        put_le32(&out, 0);
        put_le64(&out, end);
        put_le32(&out, 1);
    }
    put_le32(&out, 0x06054b50);
    put_le32(&out, 0);
    put_le16(&out, far ? 0xFFFF : (unsigned)count);
    put_le16(&out, far ? 0xFFFF : (unsigned)count);
    put_le32(&out, far ? UINT32_MAX : (uint32_t)list.size);
    put_le32(&out, far ? UINT32_MAX : (uint32_t)at);
    put_le16(&out, 0);
    return bytes_of(&out);
}
