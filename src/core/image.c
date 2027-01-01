#include "core/image.h"

#include "core/sha256.h"
#include "core/system.h"

Bytes read_file(const char *path)
{
    FILE *file = file_open(path, FILE_TO_READ);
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

enum { CARTRIDGE_LEAST = 0x40, CARTRIDGE_MOST = 64 << 20 };
/* How each dump order starts. */
static const struct {
    uint8_t mark[4], order[4];
} orders[] = {
    {{0x80, 0x37, 0x12, 0x40}, {0, 1, 2, 3}},
    {{0x37, 0x80, 0x40, 0x12}, {1, 0, 3, 2}},
    {{0x40, 0x12, 0x37, 0x80}, {3, 2, 1, 0}},
};

Bytes to_z64(Bytes raw)
{
    NEED(raw.size >= CARTRIDGE_LEAST && raw.size % 4 == 0, "the file is no Nintendo 64 image");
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
        serial[i] = letter >= 0x20 && letter < 0x7F ? (char)letter : '-'; /* a beta may name none, and its digest tells it */
    }
    out.identity = JSON_NEW({"kind", json_text("n64-z64")}, {"serial", json_text(text("%s", serial))},
                            {"revision", json_int(u8(out.data, 0x3F))}, {"size", json_int((int64_t)out.data.size)},
                            {"sha256", json_text(out.sha256)});
    return out;
}

static bool starts_as_cartridge(Store *store)
{
    uint8_t mark[4];
    if (store_size(store) < CARTRIDGE_LEAST || store_size(store) > CARTRIDGE_MOST) {
        return false;
    }
    store_read(store, 0, mark, sizeof mark);
    for (size_t i = 0; i < COUNT(orders); i++) {
        if (!memcmp(mark, orders[i].mark, sizeof mark)) {
            return true;
        }
    }
    return false;
}

/* The one image in a file, or NULL. */
static Store *cartridge_in(Store *file)
{
    if (!store_is_archive(file)) {
        return starts_as_cartridge(file) ? file : nullptr;
    }
    const Stores all = store_members(file);
    Store *out = nullptr;
    for (size_t i = 0; i < all.count; i++) {
        if (starts_as_cartridge(all.items[i])) {
            NEED(!out, "the archive %s holds more than one cartridge", store_name(file));
            out = all.items[i];
        }
    }
    return out;
}

bool n64_is_in(Store *file) { return cartridge_in(file) != nullptr; }

static void take_part(void *context, Bytes part) { put_bytes(context, part); }

Source load_n64(const char *path)
{
    Store *file = cartridge_in(store_open(path));
    NEED(file, "%s holds no Nintendo 64 image", path_name(path));
    Buffer all = {0};
    store_give(file, take_part, &all);
    return n64_source(bytes_of(&all));
}

size_t source_place(const Source *source, size_t reference)
{
    const Edition *edition = source->edition;
    if (!edition || !edition->shifts) {
        return reference;
    }
    for (size_t i = 0; i < edition->shift_count; i++) {
        if (edition->shifts[i].reference == reference) {
            return edition->shifts[i].here;
        }
    }
    fail("%s is read for characters alone, so where %#zx lies in it is not known", edition->serial, reference);
}

size_t source_member(const Source *source, const char *bank, int reference)
{
    const Edition *edition = source->edition;
    for (size_t i = 0; edition && i < edition->member_banks; i++) {
        const Numbering *numbering = &edition->members[i];
        if (strcmp(numbering->bank, bank) != 0) {
            continue;
        }
        for (size_t k = 0; k < numbering->count; k++) {
            const Run *run = &numbering->runs[k];
            if (reference >= run->reference && reference < run->reference + run->count) {
                return (size_t)(run->here + reference - run->reference);
            }
        }
        fail("%s does not tell which of its %s is the %d", edition->serial, bank, reference);
    }
    return (size_t)reference;
}

static thread_local const Edition *converted;

void pictures_of(const Edition *edition) { converted = edition; }

int picture_number(int here)
{
    if (!converted || !converted->pictures || here < 0) {
        return here;
    }
    int own = here; /* how many pictures before it the reference image lacks */
    for (size_t i = 0; i < converted->picture_runs; i++) {
        const Run *run = &converted->pictures[i];
        if (here >= run->here && here < run->here + run->count) {
            return run->reference + here - run->here;
        }
        own -= run->here < here ? run->count : 0;
    }
    return converted->picture_count + own;
}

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
