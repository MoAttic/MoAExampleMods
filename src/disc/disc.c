#include "disc/disc.h"

#include <ctype.h>

#include "core/progress.h"
#include "core/sha256.h"

static const DiscFormat *const FORMATS[] = {&disc_chd, &disc_raw};

enum {
    CACHED = 64, /* blocks */
    LABEL = 16,  /* the sector that describes the volume */
    VOLUME_NAME = 40, VOLUME_NAME_SIZE = 32, VOLUME_SIZE = 80, SECTOR_SIZE = 128, ROOT = 156,
    SHEET_MOST = 1 << 16,
};

static const DiscFormat *format_of(Store *store)
{
    for (size_t i = 0; i < COUNT(FORMATS); i++) {
        if (FORMATS[i]->fits(store)) {
            return FORMATS[i];
        }
    }
    return nullptr;
}

/* ---- the image in a file ---- */

static bool is_sheet(const Store *store)
{
    const char *ending = strrchr(store_name(store), '.');
    return ending && tolower((unsigned char)ending[1]) == 'c' && tolower((unsigned char)ending[2]) == 'u' &&
           tolower((unsigned char)ending[3]) == 'e' && !ending[4] && store_size(store) <= SHEET_MOST;
}

/* The file of the first data track that a CUE sheet names. */
static Store *track_of(Store *sheet)
{
    const Bytes raw = store_bytes(sheet, 0, (size_t)store_size(sheet));
    const char *all = text("%.*s", (int)raw.size, (const char *)raw.data), *track = strstr(all, " MODE"), *file = nullptr;
    for (const char *at = all; track && (at = strstr(at, "FILE \"")) && at < track; at++) {
        file = at + strlen("FILE \"");
    }
    NEED(file && strchr(file, '"'), "the sheet %s names no file with a data track", store_name(sheet));
    return store_beside(sheet, text("%.*s", (int)strcspn(file, "\""), file));
}

/* The one image in a file, or NULL. An archive often holds the sheet of its image too, which says nothing more. */
static Store *image_in(Store *file)
{
    if (is_sheet(file)) {
        file = track_of(file);
    }
    if (!store_is_archive(file)) {
        return format_of(file) ? file : nullptr;
    }
    const Stores all = store_members(file);
    Store *out = nullptr;
    for (size_t i = 0; i < all.count; i++) {
        if (format_of(all.items[i])) {
            NEED(!out, "the archive %s holds more than one disc", store_name(file));
            out = all.items[i];
        }
    }
    return out;
}

bool disc_is_in(Store *file) { return image_in(file) != nullptr; }

/* ---- sectors ---- */

/* The sectors of a block, which stay until 63 others were read. */
static const uint8_t *read_block(Disc *disc, size_t number)
{
    for (size_t i = 0; i < CACHED; i++) {
        if (disc->cache.items[i].block == number + 1) {
            return disc->cache.items[i].data;
        }
    }
    const size_t slot = disc->cache.next;
    disc->cache.next = (slot + 1) % CACHED;
    disc->cache.items[slot].block = 0;
    if (!disc->cache.items[slot].data) {
        disc->cache.items[slot].data = mem(disc->each, DISC_SECTOR);
    }
    disc->format->block(disc, number, disc->cache.items[slot].data);
    disc->cache.items[slot].block = number + 1;
    return disc->cache.items[slot].data;
}

static void read_sectors(Disc *disc, size_t first, size_t skip, uint8_t *out, size_t size)
{
    for (size_t done = 0; done < size; first++, skip = 0) {
        NEED(first < disc->sectors, "sector %zu leaves the disc of %zu", first, disc->sectors);
        size_t take = DISC_SECTOR - skip < size - done ? DISC_SECTOR - skip : size - done;
        memcpy(out + done, read_block(disc, first / disc->each) + first % disc->each * DISC_SECTOR + skip, take);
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

static const char *volume_name(Bytes label)
{
    size_t size = VOLUME_NAME_SIZE;
    while (size && label.data[VOLUME_NAME + size - 1] == ' ') {
        size--;
    }
    return text("%.*s", (int)size, (const char *)label.data + VOLUME_NAME);
}

Disc *disc_open_store(Store *file)
{
    Disc *out = mem(1, sizeof *out);
    out->store = image_in(file);
    NEED(out->store, "%s holds no disc that is read here", store_name(file));
    out->format = format_of(out->store);
    out->cache.items = mem(CACHED, sizeof *out->cache.items);
    out->format->open(out);
    uint8_t *label = mem(DISC_SECTOR, 1);
    read_sectors(out, LABEL, 0, label, DISC_SECTOR);
    out->label = (Bytes){label, DISC_SECTOR};
    NEED(!memcmp(label, "\1CD001\1", 7) && le16(out->label, SECTOR_SIZE) == DISC_SECTOR, "sector 16 of the disc is no ISO 9660 volume");
    out->volume = volume_name(out->label);
    /* An image may hold empty sectors behind the volume, which are no part of the release. */
    const size_t sectors = le32(out->label, VOLUME_SIZE);
    NEED(sectors <= out->sectors, "%s is cut short: it holds %zu of %zu sectors", store_name(out->store), out->sectors, sectors);
    out->sectors = sectors;
    read_folder(out, "", le32(out->label, ROOT + 2), le32(out->label, ROOT + 10), 0);
    return out;
}

Disc *disc_open(const char *path) { return disc_open_store(store_open(path)); }

const char *disc_mark(const Disc *disc)
{
    Buffer all = {0};
    put_bytes(&all, disc->label);
    for (size_t i = 0; i < disc->files.count; i++) {
        const DiscFile *file = &disc->files.items[i];
        put_text(&all, text("%s %u %u\n", file->path, file->sector, file->size));
    }
    return sha256_text(bytes_of(&all));
}

typedef struct {
    const Disc *disc;
    Sha256 hash;
    uint64_t done, whole;
} Proof;

static void prove_part(void *context, Bytes part)
{
    Proof *proof = context;
    const uint64_t left = proof->whole - proof->done;
    const size_t size = left < part.size ? (size_t)left : part.size;
    sha256_add(&proof->hash, part.data, size);
    const uint64_t before = proof->done >> 20;
    proof->done += size;
    if (proof->done >> 20 != before) {
        tell(MOA_MODS_CHECKING, store_name(proof->disc->store), proof->done >> 20, proof->whole >> 20);
    }
}

const char *disc_prove(Disc *disc)
{
    Proof proof = {.disc = disc, .whole = (uint64_t)disc->sectors * DISC_SECTOR};
    uint8_t digest[32];
    sha256_start(&proof.hash);
    disc->format->prove(disc, prove_part, &proof);
    NEED(proof.done == proof.whole, "%s is cut short", store_name(disc->store));
    sha256_end(&proof.hash, digest);
    return hex_text(digest);
}

/* An S and three capitals, an underscore, three digits, a point and two digits. */
static bool is_boot(const char *name)
{
    static const char FORM[] = "SAAA_000.00";
    for (size_t i = 0; i < sizeof FORM; i++) {
        const unsigned char letter = (unsigned char)name[i];
        const bool good = i && FORM[i] == 'A' ? isupper(letter) : FORM[i] == '0' ? isdigit(letter) : name[i] == FORM[i];
        if (!good) {
            return false;
        }
    }
    return true;
}

const char *disc_boot(const Disc *disc)
{
    for (size_t i = 0; i < disc->files.count; i++) {
        if (is_boot(disc->files.items[i].path)) {
            return disc->files.items[i].path;
        }
    }
    return nullptr;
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
