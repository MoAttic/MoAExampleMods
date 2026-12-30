#include "core/image.h"

#include <errno.h>
#include <stdio.h>

#include "core/sha256.h"
#include "core/zip.h"

Bytes read_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    NEED(file, "%s: %s", path, strerror(errno));
    Buffer out = {0};
    static uint8_t part[1 << 16];
    size_t size;
    while ((size = fread(part, 1, sizeof part, file)) > 0) {
        put(&out, part, size);
    }
    bool broken = ferror(file) != 0;
    fclose(file);
    NEED(!broken, "%s cannot be read to its end", path);
    return bytes_of(&out);
}

Bytes to_z64(Bytes raw)
{
    static const struct {
        uint8_t mark[4], order[4];
    } orders[] = {
        {{0x80, 0x37, 0x12, 0x40}, {0, 1, 2, 3}},
        {{0x37, 0x80, 0x40, 0x12}, {1, 0, 3, 2}},
        {{0x40, 0x12, 0x37, 0x80}, {3, 2, 1, 0}},
    };
    NEED(raw.size >= 0x40 && raw.size % 4 == 0, "the file is no Nintendo 64 image");
    for (size_t i = 0; i < COUNT(orders); i++) {
        if (!memcmp(raw.data, orders[i].mark, 4)) {
            uint8_t *out = mem(raw.size, 1);
            for (size_t at = 0; at < raw.size; at++) {
                out[at] = raw.data[at / 4 * 4 + orders[i].order[at % 4]];
            }
            return (Bytes){out, raw.size};
        }
    }
    fail("the file is no Nintendo 64 image");
}

Source n64_source(Bytes raw)
{
    Source out = {.data = to_z64(raw)};
    out.sha256 = sha256_text(out.data);
    char serial[5] = {0};
    for (size_t i = 0; i < 4; i++) {
        unsigned letter = u8(out.data, 0x3B + i);
        NEED(letter >= 0x20 && letter < 0x7F, "the image names no serial number");
        serial[i] = (char)letter;
    }
    out.identity = JSON_NEW({"kind", json_text("n64-z64")}, {"serial", json_text(text("%s", serial))},
                            {"revision", json_int(u8(out.data, 0x3F))}, {"size", json_int((int64_t)out.data.size)},
                            {"sha256", json_text(out.sha256)});
    return out;
}

Source open_n64(Bytes raw)
{
    if (raw.size > 4 && !memcmp(raw.data, "PK\3\4", 4)) {
        ZipFiles files = zip_read(raw);
        NEED(files.count == 1, "the archive holds %zu files and not one image", files.count);
        raw = files.items[0].data;
    }
    return n64_source(raw);
}

Source load_n64(const char *path) { return open_n64(read_file(path)); }

Json *source_span_of(const Source *source, size_t start, size_t end, const Where *where, size_t count)
{
    NEED(start < end && end <= source->data.size, "the span %zu to %zu leaves the image of %zu bytes", start, end,
         source->data.size);
    Json *out = JSON_NEW({"start", json_text(text("0x%08zx", start))}, {"end", json_text(text("0x%08zx", end))},
                         {"sha256", json_text(sha256_text(cut(source->data, start, end)))});
    for (size_t i = 0; i < count; i++) {
        json_set(out, where[i].name, json_int(where[i].value));
    }
    return out;
}
