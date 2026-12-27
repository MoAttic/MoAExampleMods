/* The tables of the cartridge: one level archive, the actors that its scenery names and the warps. */
#include "games/turok1/turok1.h"

static const double FIXED = 0.029296875; /* source units for one step of a vertex of the walked mesh */
static const double TILE = 38.272, HEIGHT_STEP = 5.12;
enum { PARTS = 6, NEGATIVE_X = 16, NEGATIVE_Z = 32, ACTOR = 80, VARIATION = 77 }; /* an actor row and its variation byte */

/* The rows of a table in byte planes. An empty one is eight zero bytes. A table may keep 4 more bytes. */
static BytesList plane_rows(Bytes raw, size_t stride)
{
    raw = plain(raw);
    if (raw.size == 8 && all_zero(raw)) {
        return (BytesList){0};
    }
    size_t end = 8 + stride * be32(raw, 4);
    return table(raw, stride, true, raw.size == end + 4 ? 4 : 0);
}

static Vec floats_at(Bytes row, size_t at) { return (Vec){{be_float(row, at), be_float(row, at + 4), be_float(row, at + 8)}}; }

int turok1_variation(const BytesList *actors, int actor) { return n64_variation(member(actors, (size_t)actor), VARIATION); }

static Placement compact(Bytes row, const BytesList *actors)
{
    double scale = be_float(row, 0), x = TILE * u8(row, 16), z = TILE * u8(row, 17);
    unsigned bits = u8(row, 14);
    return (Placement){.object = (int)be16(row, 4), .variation = turok1_variation(actors, (int)be16(row, 8)),
                       .at = {{bits & NEGATIVE_X ? -x : x, HEIGHT_STEP * be16s(row, 12), bits & NEGATIVE_Z ? -z : z}},
                       .scale = {{scale, scale, scale}}, .turns = (int)(bits & 3), .quat = NO_TURN};
}

static Placement fixed(Bytes row, const BytesList *actors)
{
    Placement out = {.object = (int)be16(row, 36), .variation = turok1_variation(actors, (int)be16(row, 40)),
                     .at = floats_at(row, 0), .scale = floats_at(row, 12), .turns = -1};
    for (size_t k = 0; k < 4; k++) {
        out.quat.v[k] = s8(row, 44 + k) / 127.0;
    }
    return out;
}

static void read_walked(Level *level, Bytes part)
{
    BytesList geometry = members(part);
    level->infos = plane_rows(member(&geometry, 0), 72);
    BytesList points = plane_rows(member(&geometry, 1), 16), faces = plane_rows(member(&geometry, 2), 16);
    level->points = mem(points.count, sizeof *level->points);
    level->point_count = points.count;
    for (size_t i = 0; i < 3 * points.count; i++) {
        level->points[i / 3].v[i % 3] = be32s(points.items[i / 3], 4 * (i % 3)) * FIXED;
    }
    level->triangles = mem(faces.count, sizeof *level->triangles);
    level->triangle_count = faces.count;
    NEED(faces.count, "the level has no ground");
    for (size_t i = 0; i < faces.count; i++) {
        Walked *t = &level->triangles[i];
        t->info = (int)be16(faces.items[i], 0);
        t->flags = (int)be16(faces.items[i], 2);
        NEED((size_t)t->info < level->infos.count, "a triangle names no region info");
        for (size_t k = 0; k < 3; k++) {
            t->corner[k] = (int)be16(faces.items[i], 4 + 2 * k);
            t->neighbour[k] = (int)be16(faces.items[i], 10 + 2 * k);
            NEED((size_t)t->corner[k] < points.count, "a triangle names no vertex");
            NEED(t->neighbour[k] == NO_NEIGHBOUR || (size_t)t->neighbour[k] < faces.count, "a triangle names no neighbour");
        }
    }
}

Level level_read(const Source *source, size_t archive)
{
    Spans bank = layout_bank(&TUROK1, source, "levels");
    Span span = span_at(&bank, archive, "level");
    Level out = {.parts = members(cut(source->data, span.start, span.end)),
                 .source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK1, "levels")},
                                       {"index", (int64_t)archive})};
    Span bank_at = layout_span(&TUROK1, source, "actors");
    BytesList actors = rows(cut(source->data, bank_at.start, bank_at.end), ACTOR);
    out.actor_source = SOURCE_SPAN(source, bank_at.start, bank_at.end, {"slot", (int64_t)layout_slot(&TUROK1, "actors")});
    NEED(out.parts.count == PARTS, "archive %zu holds %zu parts and not %d", archive, out.parts.count, PARTS);
    read_walked(&out, out.parts.items[1]);
    BytesList instances = plane_rows(out.parts.items[2], 36);
    for (size_t i = 0; i < instances.count; i++) {
        Bytes row = instances.items[i];
        PUSH(&out.instances, (Thing){(int)be16(row, 0), (int)be16(row, 4), floats_at(row, 12), floats_at(row, 24), 0});
    }
    BytesList cells = members(out.parts.items[4]);
    for (size_t i = 0; i < cells.count; i++) {
        Bytes cell = plain(cells.items[i]);
        if (!be32(cell, 0)) { /* a set of no members */
            continue;
        }
        BytesList groups = members(cell);
        NEED(groups.count == 3, "a cell of the level holds %zu tables", groups.count);
        BytesList small = plane_rows(groups.items[0], 24), large = plane_rows(groups.items[1], 48),
                  items = plane_rows(groups.items[2], 28);
        for (size_t k = 0; k < small.count; k++) {
            PUSH(&out.placements, compact(small.items[k], &actors));
        }
        for (size_t k = 0; k < large.count; k++) {
            PUSH(&out.placements, fixed(large.items[k], &actors));
        }
        for (size_t k = 0; k < items.count; k++) {
            Bytes row = items.items[k];
            PUSH(&out.pickups, (Thing){.object = (int)be16(row, 16), .actor = (int)be16(row, 20), .at = floats_at(row, 0),
                                       .radius = be_float(row, 12)});
        }
    }
    return out;
}

Warps warps_read(const Source *source, size_t archive)
{
    Span span = layout_span(&TUROK1, source, "warps");
    BytesList parts = members(cut(source->data, span.start, span.end));
    BytesList keys = table(plain(member(&parts, 0)), 4, false, 0), found = table(plain(member(&parts, 1)), 20, false, 0);
    NEED(keys.count == found.count, "the warp table has %zu keys for %zu warps", keys.count, found.count);
    Warps out = {.source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK1, "warps")})};
    for (size_t i = 0; i < found.count; i++) {
        Bytes row = found.items[i];
        if (be16(row, 16) == archive) {
            PUSH(&out, (Warp){(int)be32(keys.items[i], 0), floats_at(row, 0), be_float(row, 12)});
        }
    }
    return out;
}
