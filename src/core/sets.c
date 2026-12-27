#include "core/sets.h"

enum { LARGEST_SET = 8192 };

Spans spans(Bytes data, size_t at)
{
    NEED(at + 8 <= data.size, "the bytes are too short for a set");
    size_t count = be32(data, at), head = 8 + 4 * count;
    NEED(count <= LARGEST_SET && at + head <= data.size, "a set of %zu members does not fit", count);
    Spans out = {.items = mem(count, sizeof *out.items), .count = count};
    size_t before = be32(data, at + 4) & 0x7FFFFFFF;
    NEED(before >= head && before <= head + 64, "the offsets of a set do not rise inside it");
    for (size_t i = 0; i < count; i++) {
        size_t next = be32(data, at + 8 + 4 * i) & 0x7FFFFFFF;
        NEED(next >= before, "the offsets of a set do not rise inside it");
        out.items[i] = (Span){at + before, at + next};
        before = next;
    }
    NEED(at + before <= data.size, "the offsets of a set do not rise inside it");
    return out;
}

Span span_at(const Spans *list, size_t index, const char *what)
{
    NEED(index < list->count, "there is no %s %zu", what, index);
    return list->items[index];
}

Bytes plain(Bytes data) { return data.size >= 3 && !memcmp(data.data, "RNC", 3) ? rnc_unpack(data) : data; }

BytesList members(Bytes data)
{
    data = plain(data);
    Spans found = spans(data, 0);
    BytesList out = {.items = mem(found.count, sizeof *out.items), .count = found.count};
    for (size_t i = 0; i < found.count; i++) {
        out.items[i] = cut(data, found.items[i].start, found.items[i].end);
    }
    return out;
}

Bytes member(const BytesList *list, size_t index)
{
    NEED(index < list->count, "a set of %zu members holds no member %zu", list->count, index);
    return list->items[index];
}

BytesList table(Bytes data, size_t stride, bool planes, size_t tail)
{
    NEED(data.size >= 8 && be32(data, 0) == stride, "the bytes are no table of stride %zu", stride);
    size_t count = be32(data, 4), end = 8 + stride * count;
    NEED(end <= data.size, "a table of %zu rows does not end where its bytes end", count);
    Bytes rest = cut(data, end, data.size);
    NEED(tail ? rest.size == tail : rest.size <= 7 && all_zero(rest), "a table of %zu rows does not end where its bytes end",
         count);
    BytesList out = {.items = mem(count, sizeof *out.items), .count = count};
    uint8_t *turned = planes ? mem(count * stride, 1) : nullptr;
    for (size_t i = 0; i < count; i++) {
        if (planes) {
            for (size_t k = 0; k < stride; k++) {
                turned[i * stride + k] = data.data[8 + k * count + i];
            }
            out.items[i] = (Bytes){turned + i * stride, stride};
        } else {
            out.items[i] = cut(data, 8 + i * stride, 8 + (i + 1) * stride);
        }
    }
    return out;
}

BytesList rows(Bytes raw, size_t stride)
{
    raw = plain(raw);
    return raw.size == 8 && all_zero(raw) ? (BytesList){0} : table(raw, stride, false, 0);
}
