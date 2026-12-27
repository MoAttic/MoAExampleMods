#include "core/zip.h"

#include "shimmy/payload.h"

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
        NEED(shimmy_inflate_raw(out.data, out.size, &used, data, plain, &size) && size == plain && used == packed,
             "%s of the archive cannot be unpacked", name);
        out = (Bytes){data, plain};
    }
    NEED(out.size == plain && shimmy_crc32(0, out.data, out.size) == le32(archive, entry + 16),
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
        uint32_t crc = shimmy_crc32(0, file->data.data, file->data.size);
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
