#include "core/warps.h"

#include "core/files.h"

enum { WARP = 20 }; /* bytes of a row */

Warps warps_read(const Layout *layout, const Source *source)
{
    Span span = layout_span(layout, source, "warps");
    BytesList parts = members(cut(source->data, span.start, span.end));
    BytesList keys = table(plain(member(&parts, 0)), 4, false, 0), places = table(plain(member(&parts, 1)), WARP, false, 0);
    NEED(keys.count == places.count, "the warp table has %zu numbers and %zu places", keys.count, places.count);
    Warps out = {.source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(layout, "warps")})};
    for (size_t i = 0; i < keys.count; i++) {
        Bytes row = places.items[i];
        PUSH(&out, (Warp){(int)be32(keys.items[i], 0), {{be_float(row, 0), be_float(row, 4), be_float(row, 8)}}, be_float(row, 12), be16(row, 16)});
    }
    return out;
}
