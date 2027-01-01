#include "core/store.h"

#include <stdlib.h>

#include "core/deflate.h"
#include "core/system.h"

enum {
    PART = 1 << 20,
    FED = 1 << 16,
    APART = 8 << 20, /* bytes between two places where the unpacking can start again */
    MEMBERS_MOST = 256,
    LIST_MOST = 1 << 20,
};
/* The records of a ZIP archive with their sizes. */
enum { END = 22, END_TAIL = 0xFFFF, FAR_END = 56, FAR_LOCATOR = 20, ENTRY = 46, LOCAL = 30, FAR_FACTS = 1, LOCKED = 1, AS_IT_IS = 0, DEFLATED = 8 };
static const uint32_t END_MARK = 0x06054b50, FAR_END_MARK = 0x06064b50, FAR_LOCATOR_MARK = 0x07064b50, ENTRY_MARK = 0x02014b50,
                      LOCAL_MARK = 0x04034b50, IN_FAR = 0xFFFFFFFF;

/* The open file, which the files of an archive share. It outlives the memory of a run that is refused, so that it is closed after one. */
typedef struct Held Held;
struct Held {
    FILE *file;
    Held *other; /* that was opened before */
};

/* A place between two blocks of the packed stream, with the bytes before it that a block may repeat. */
typedef struct {
    uint64_t bits, made;
    const uint8_t *window;
} Mark;

/* An unpacking that goes on from read to read. The buffer ends with the bytes before made. */
typedef struct {
    Inflater stream;
    uint64_t base;       /* the byte of the packed stream that the unpacking started at */
    uint64_t next, made; /* the packed byte that is fed next, and how much is unpacked */
    size_t kept;         /* bytes of the buffer that hold what was unpacked */
    uint8_t *buffer, *fed;
    struct {
        Mark *items;
        size_t count, room;
    } marks;
} Unpacking;

struct Store {
    Held *held;
    const char *folder, *name;
    uint64_t start, packed, size;
    const Store *archive; /* that holds it, or NULL for a file as it lies */
    unsigned method;
    uint32_t crc;
    Unpacking *unpacking;
};

static Held *opened;

Store *store_open(const char *path)
{
    FileFacts facts;
    NEED(file_facts(path, &facts) && !facts.folder, "%s: there is no such file", path);
    FILE *file = file_open(path, FILE_TO_READ);
    Held *held = malloc(sizeof *held);
    if (!held) {
        (void)fclose(file);
        fail("there is no memory for %s", path);
    }
    *held = (Held){file, opened};
    opened = held;
    Store *out = mem(1, sizeof *out);
    const char *name = path_name(path);
    *out = (Store){.held = held, .folder = text("%.*s", (int)(name - path), path), .name = text("%s", name), .packed = facts.size, .size = facts.size};
    return out;
}

void store_close_all(void)
{
    while (opened) {
        Held *last = opened;
        opened = last->other;
        (void)fclose(last->file);
        free(last);
    }
}

const char *store_name(const Store *store) { return store->name; }

uint64_t store_size(const Store *store) { return store->size; }

/* ---- unpacking ---- */

static void file_part(const Store *store, uint64_t at, uint8_t *out, size_t size)
{
    file_seek(store->held->file, at);
    NEED(fread(out, 1, size, store->held->file) == size, "%s ends early", store->name);
}

static Bytes feed(void *context)
{
    Store *store = context;
    Unpacking *u = store->unpacking;
    const uint64_t left = store->packed - u->next;
    const size_t size = left < FED ? (size_t)left : FED;
    if (size) {
        file_part(store, store->start + u->next, u->fed, size);
    }
    u->next += size;
    return (Bytes){u->fed, size};
}

static void start_at(Store *store, const Mark *mark)
{
    Unpacking *u = store->unpacking;
    u->base = u->next = mark->bits / 8;
    u->made = mark->made;
    u->kept = mark->window ? INFLATE_WINDOW : 0;
    if (mark->window) {
        memcpy(u->buffer, mark->window, INFLATE_WINDOW);
    }
    inflate_start(&u->stream, feed, store, (unsigned)(mark->bits % 8));
}

/* Goes back to the last mark before a place, or ahead to one that is nearer than where the unpacking stands. */
static void go_to(Store *store, uint64_t at)
{
    if (!store->unpacking) {
        store->unpacking = mem(1, sizeof *store->unpacking);
        store->unpacking->buffer = mem(INFLATE_WINDOW + PART, 1);
        store->unpacking->fed = mem(FED, 1);
        PUSH(&store->unpacking->marks, (Mark){0});
        start_at(store, &store->unpacking->marks.items[0]);
    }
    Unpacking *u = store->unpacking;
    const Mark *best = &u->marks.items[0];
    for (size_t i = 0; i < u->marks.count && u->marks.items[i].made <= at; i++) {
        best = &u->marks.items[i];
    }
    if (at < u->made - u->kept || best->made > u->made) {
        start_at(store, best);
    }
}

/* Unpacks the next part. It stops early where a mark is due, to set one between two blocks. */
static void unpack_more(Store *store)
{
    Unpacking *u = store->unpacking;
    const size_t window = u->kept < INFLATE_WINDOW ? u->kept : INFLATE_WINDOW;
    memmove(u->buffer, u->buffer + u->kept - window, window);
    const uint64_t left = store->size - u->made;
    const size_t room = left < PART ? (size_t)left : PART;
    const bool due = u->made >= u->marks.items[u->marks.count - 1].made + APART;
    const size_t end = inflate_some(&u->stream, u->buffer, window, window + room, due);
    NEED(!u->stream.broken && (end > window || u->stream.phase == INFLATE_BETWEEN), "%s of the archive cannot be unpacked", store->name);
    u->made += end - window;
    u->kept = end;
    if (due && u->stream.phase == INFLATE_BETWEEN && !u->stream.last && u->kept >= INFLATE_WINDOW) {
        uint8_t *kept = mem(INFLATE_WINDOW, 1);
        memcpy(kept, u->buffer + u->kept - INFLATE_WINDOW, INFLATE_WINDOW);
        PUSH(&u->marks, (Mark){8 * u->base + inflate_place(&u->stream), u->made, kept});
    }
}

static void need_range(const Store *store, uint64_t start, uint64_t size)
{
    NEED(start <= store->size && size <= store->size - start, "%s ends early", store->name);
}

void store_read(Store *store, uint64_t start, uint8_t *out, size_t size)
{
    need_range(store, start, size);
    if (!size) {
        return;
    }
    if (store->method == AS_IT_IS) {
        file_part(store, store->start + start, out, size);
        return;
    }
    go_to(store, start);
    Unpacking *u = store->unpacking;
    for (size_t done = 0; done < size;) {
        const uint64_t at = start + done;
        if (at >= u->made) {
            unpack_more(store);
            continue;
        }
        const size_t from = u->kept - (size_t)(u->made - at), held = u->kept - from, take = held < size - done ? held : size - done;
        memcpy(out + done, u->buffer + from, take);
        done += take;
    }
}

Bytes store_bytes(Store *store, uint64_t start, size_t size)
{
    need_range(store, start, size);
    uint8_t *out = mem(size, 1);
    store_read(store, start, out, size);
    return (Bytes){out, size};
}

void store_give(Store *store, void (*take)(void *context, Bytes part), void *context)
{
    uint8_t *part = mem(PART, 1);
    uint32_t crc = 0;
    for (uint64_t at = 0; at < store->size;) {
        const size_t size = store->size - at < PART ? (size_t)(store->size - at) : PART;
        store_read(store, at, part, size);
        crc = store->archive ? crc32_add(crc, (Bytes){part, size}) : 0;
        take(context, (Bytes){part, size});
        at += size;
    }
    NEED(!store->archive || crc == store->crc, "%s of the archive fails its checksum", store->name);
}

/* ---- archives ---- */

static uint64_t le64(Bytes data, size_t at) { return le32(data, at) | (uint64_t)le32(data, at + 4) << 32; }

bool store_is_archive(Store *store)
{
    uint8_t mark[4];
    if (store->size < END) {
        return false;
    }
    store_read(store, 0, mark, sizeof mark);
    return le32((Bytes){mark, sizeof mark}, 0) == LOCAL_MARK;
}

/* Where the list of the files lies, its bytes and how many it names. */
typedef struct {
    uint64_t start, size, count;
} List;

static List find_list(Store *archive)
{
    const size_t size = archive->size < END + END_TAIL ? (size_t)archive->size : END + END_TAIL;
    const uint64_t first = archive->size - size;
    const Bytes tail = store_bytes(archive, first, size);
    for (size_t at = size - END + 1; at-- > 0;) {
        if (le32(tail, at) != END_MARK) {
            continue;
        }
        const List near = {le32(tail, at + 16), le32(tail, at + 12), le16(tail, at + 10)};
        if (at < FAR_LOCATOR || le32(tail, at - FAR_LOCATOR) != FAR_LOCATOR_MARK) {
            return near;
        }
        const Bytes end = store_bytes(archive, le64(tail, at - FAR_LOCATOR + 8), FAR_END);
        NEED(le32(end, 0) == FAR_END_MARK, "the end of the archive %s is broken", archive->name);
        return (List){le64(end, 48), le64(end, 40), le64(end, 32)};
    }
    fail("the file %s is no whole ZIP archive", archive->name);
}

/* A file of more than four gigabytes has its facts in an extra field, each only where the entry says so. */
static void read_far(Bytes extra, Store *file)
{
    uint64_t *const facts[] = {&file->size, &file->packed, &file->start};
    for (size_t at = 0; at + 4 <= extra.size;) {
        const size_t size = le16(extra, at + 2);
        const Bytes field = cut(extra, at + 4, at + 4 + size);
        size_t used = 0;
        for (size_t i = 0; le16(extra, at) == FAR_FACTS && i < COUNT(facts); i++) {
            if (*facts[i] == IN_FAR) {
                *facts[i] = le64(field, used);
                used += 8;
            }
        }
        at += 4 + size;
    }
}

Stores store_members(Store *archive)
{
    const List list = find_list(archive);
    NEED(list.count <= MEMBERS_MOST && list.size <= LIST_MOST, "the archive %s holds too many files for one image", archive->name);
    const Bytes rows = store_bytes(archive, list.start, (size_t)list.size);
    Stores out = {0};
    for (size_t i = 0, at = 0; i < list.count; i++) {
        NEED(le32(rows, at) == ENTRY_MARK, "the list of the archive %s is broken", archive->name);
        const size_t name_size = le16(rows, at + 28), extra = at + ENTRY + name_size, end = extra + le16(rows, at + 30);
        const Bytes name = cut(rows, at + ENTRY, extra);
        Store *file = mem(1, sizeof *file);
        *file = (Store){.held = archive->held, .folder = archive->folder, .name = text("%.*s", (int)name_size, (const char *)name.data),
                        .start = le32(rows, at + 42), .packed = le32(rows, at + 20), .size = le32(rows, at + 24), .archive = archive,
                        .method = le16(rows, at + 10), .crc = le32(rows, at + 16)};
        read_far(cut(rows, extra, end), file);
        const bool read = !(le16(rows, at + 8) & LOCKED) && (file->method == AS_IT_IS || file->method == DEFLATED);
        at = end + le16(rows, at + 32);
        if (!read || !file->size) {
            continue; /* a folder, or a file that only another program can open */
        }
        const Bytes head = store_bytes(archive, file->start, LOCAL);
        NEED(le32(head, 0) == LOCAL_MARK, "%s of the archive is broken", file->name);
        file->start += LOCAL + le16(head, 26) + le16(head, 28);
        NEED(file->start <= archive->size && file->packed <= archive->size - file->start &&
                 (file->method == DEFLATED || file->packed == file->size),
             "%s of the archive is broken", file->name);
        PUSH(&out, file);
    }
    return out;
}

Store *store_beside(const Store *store, const char *name)
{
    if (!store->archive) {
        return store_open(text("%s%s", store->folder, name));
    }
    const Stores all = store_members((Store *)store->archive);
    for (size_t i = 0; i < all.count; i++) {
        if (!strcmp(path_name(all.items[i]->name), name)) {
            return all.items[i];
        }
    }
    fail("the archive holds no %s, which %s names", name, store->name);
}
