#include "core/zip.h"

#include "core/deflate.h"
#include "core/system.h"

enum {
    END_BYTES = 22,
    ENTRY_BYTES = 46,
    LOCAL_BYTES = 30,
    STORED = 0,
    DEFLATED = 8,
    LOCKED = 1,           /* the flag of an encrypted member */
    FIRST_DAY = 0x21,     /* 1980-01-01 */
    VERSION = 20,
    UNIX = 3,
    LARGEST = 1 << 30,
};
static const uint32_t END_MARK = 0x06054b50, ENTRY_MARK = 0x02014b50, LOCAL_MARK = 0x04034b50;
static const uint32_t OWNER_MAY_WRITE = 0600u << 16;

static size_t find_end(Bytes archive)
{
    NEED(archive.size >= END_BYTES, "the file is no ZIP archive");
    size_t last = archive.size - END_BYTES, lowest = last > 0xFFFF ? last - 0xFFFF : 0;
    for (size_t at = last + 1; at-- > lowest;) {
        if (le32(archive, at) == END_MARK) {
            return at;
        }
    }
    fail("the file is no ZIP archive");
}

static Bytes unpack(Bytes archive, size_t entry, const char *name)
{
    unsigned method = le16(archive, entry + 10);
    size_t packed = le32(archive, entry + 20), plain = le32(archive, entry + 24), local = le32(archive, entry + 42);
    NEED(!(le16(archive, entry + 8) & LOCKED) && (method == STORED || method == DEFLATED), "%s is packed in an unknown way",
         name);
    NEED(plain <= LARGEST && le32(archive, local) == LOCAL_MARK, "%s of the archive is broken", name);
    size_t start = local + LOCAL_BYTES + le16(archive, local + 26) + le16(archive, local + 28);
    Bytes out = cut(archive, start, start + packed);
    if (method == DEFLATED) {
        uint8_t *data = mem(plain, 1);
        size_t used, size;
        NEED(deflate_read(out, data, plain, &size, &used) && size == plain && used == packed,
             "%s of the archive cannot be unpacked", name);
        out = (Bytes){data, plain};
    }
    NEED(out.size == plain && crc32_add(0, out) == le32(archive, entry + 16),
         "%s of the archive fails its checksum", name);
    return out;
}

ZipFiles zip_read(Bytes archive)
{
    size_t end = find_end(archive), count = le16(archive, end + 10), at = le32(archive, end + 16);
    ZipFiles out = {0};
    for (size_t i = 0; i < count; i++) {
        NEED(le32(archive, at) == ENTRY_MARK, "the list of the archive is broken");
        size_t size = le16(archive, at + 28);
        Bytes raw = cut(archive, at + ENTRY_BYTES, at + ENTRY_BYTES + size);
        const char *name = text("%.*s", (int)size, (const char *)raw.data);
        if (size && name[strlen(name) - 1] != '/') {
            PUSH(&out, (ZipFile){name, unpack(archive, at, name)});
        }
        at += ENTRY_BYTES + size + le16(archive, at + 30) + le16(archive, at + 32);
    }
    return out;
}

size_t zip_count(Bytes archive) { return le16(archive, find_end(archive) + 10); }

typedef struct {
    FILE *file;
    const char *name;
    uint64_t size;
    Bytes out;
} Peek;

static Bytes read_part(const Peek *peek, uint64_t start, size_t size)
{
    NEED(size <= LARGEST && start <= peek->size && size <= peek->size - start, "the archive ends early");
    uint8_t *out = mem(size, 1);
    file_seek(peek->file, start);
    NEED(fread(out, 1, size, peek->file) == size, "the archive cannot be read");
    return (Bytes){out, size};
}

static void peek_at(void *context)
{
    Peek *peek = context;
    NEED(peek->size >= END_BYTES, "the file is no ZIP archive");
    Bytes end = read_part(peek, peek->size - END_BYTES, END_BYTES);
    NEED(le32(end, 0) == END_MARK, "the file is no archive that this library wrote");
    Bytes list = read_part(peek, le32(end, 16), le32(end, 12));
    for (size_t i = 0, at = 0; i < le16(end, 10); i++) {
        size_t size = le16(list, at + 28);
        NEED(le32(list, at) == ENTRY_MARK, "the list of the archive is broken");
        if (size == strlen(peek->name) && same_bytes(cut(list, at + ENTRY_BYTES, at + ENTRY_BYTES + size), (Bytes){(const uint8_t *)peek->name, size})) {
            const uint64_t local = le32(list, at + 42);
            peek->out = read_part(peek, local + LOCAL_BYTES + size, le32(list, at + 24));
            NEED(le16(list, at + 10) == STORED && crc32_add(0, peek->out) == le32(list, at + 16), "%s of the archive is broken", peek->name);
            return;
        }
        at += ENTRY_BYTES + size;
    }
    fail("the archive holds no %s", peek->name);
}

Bytes zip_peek(const char *path, const char *name)
{
    FileFacts facts;
    NEED(file_facts(path, &facts), "there is no file %s", path);
    Peek peek = {.file = file_open(path, FILE_TO_READ), .name = name, .size = facts.size};
    bool good = run_trapped(peek_at, &peek);
    (void)fclose(peek.file);
    NEED(good, "%s: %s", path, text("%s", fail_message));
    return peek.out;
}

/* The fields that a local header and an entry of the list share. */
static void put_common(Buffer *out, const ZipFile *file, uint32_t crc)
{
    put_le16(out, VERSION);
    put_le16(out, 0);
    put_le16(out, STORED);
    put_le16(out, 0);
    put_le16(out, FIRST_DAY);
    put_le32(out, crc);
    put_le32(out, (uint32_t)file->data.size);
    put_le32(out, (uint32_t)file->data.size);
    put_le16(out, (unsigned)strlen(file->name));
    put_le16(out, 0);
}

Bytes zip_write(const ZipFiles *files)
{
    Buffer out = {0}, list = {0};
    NEED(files->count <= 0xFFFF, "%zu files are too many for one archive", files->count);
    for (size_t i = 0; i < files->count; i++) {
        const ZipFile *file = &files->items[i];
        NEED(out.size + file->data.size < UINT32_MAX - LARGEST, "the archive grows too large");
        uint32_t crc = crc32_add(0, file->data);
        put_le32(&list, ENTRY_MARK);
        put_u8(&list, VERSION);
        put_u8(&list, UNIX);
        put_common(&list, file, crc);
        put_le16(&list, 0); /* no comment, disk 0, no inner attributes */
        put_le16(&list, 0);
        put_le16(&list, 0);
        put_le32(&list, OWNER_MAY_WRITE);
        put_le32(&list, (uint32_t)out.size);
        put_text(&list, file->name);
        put_le32(&out, LOCAL_MARK);
        put_common(&out, file, crc);
        put_text(&out, file->name);
        put_bytes(&out, file->data);
    }
    uint32_t start = (uint32_t)out.size;
    put_bytes(&out, bytes_of(&list));
    put_le32(&out, END_MARK);
    put_le32(&out, 0);
    put_le16(&out, (unsigned)files->count);
    put_le16(&out, (unsigned)files->count);
    put_le32(&out, (uint32_t)list.size);
    put_le32(&out, start);
    put_le16(&out, 0);
    return bytes_of(&out);
}
