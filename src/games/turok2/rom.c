/* The cartridge tables of a Turok 2 level archive and of the objects, actors and textures that it names.
 *
 * A level archive is a set of 9 parts. Part 0 is the light block, part 1 the walked mesh with its region records, part 3 the instances,
 * part 5 the grid cells, part 6 the cloud layers and part 8 the name. A cell holds four tables: compact scenery, free scenery, pickups
 * and light effects, and the last one is not read. Every table lies in byte planes, except the clouds. The walked mesh is the ground
 * that the game moves on, as in Turok 1. The scenery has no collision of its own. */
#include <math.h>

#include "games/turok2/turok2.h"

enum { WARP_KEYS = 0x1F0833C, WARP_ROWS = 0x1F087EC, WARP_END = 0x1F09F3C, WARP = 20 };
enum { PLATFORM = 120, TICKS = 15 }; /* bytes of a platform actor, whose times are fifteenths of a second */
enum { PARTS = 9, ACTORS_START = 0x0171BB84, ACTORS_END = 0x0171F88C, NEGATIVE_X = 16, NEGATIVE_Z = 32, VARIATION = 18 };
static const double FIXED = 0.029296875; /* source units for one step of a vertex of the walked mesh */
static const double GRID = 51.2;         /* source units between two places of compact scenery: tiles of 921.6 stand 18 apart */

/* The rows of one table. An empty one is an 8 byte marker. */
static BytesList table_rows(Bytes part, size_t stride, bool planes)
{
    part = plain(part);
    return part.size == 8 ? (BytesList){0} : table(part, stride, planes, 0);
}

static Vec floats_at(Bytes row, size_t at) { return (Vec){{be_float(row, at), be_float(row, at + 4), be_float(row, at + 8)}}; }

/* A row on a grid of GRID units, with steps of 5.12 for the height and of 10.24 for its box. */
static Thing compact(Bytes row)
{
    double scale = be_float(row, 4), x = GRID * u8(row, 25), z = GRID * u8(row, 26);
    unsigned bits = u8(row, 24);
    double half = (bits & 3) * M_PI / 4;
    Thing out = {.object = (int)be16(row, 8), .actor = (int)be16(row, 14), .scale = {{scale, scale, scale}},
                 .turn = {{0, sin(half), 0, cos(half)}},
                 .at = {{bits & NEGATIVE_X ? -x : x, 5.12 * be16s(row, 16), bits & NEGATIVE_Z ? -z : z}}};
    for (size_t k = 0; k < 6; k++) {
        out.bounds[k] = 10.24 * s8(row, 18 + (k < 3 ? 2 * k : 2 * (k - 3) + 1));
    }
    return out;
}

static Thing placed_free(Bytes row)
{
    Thing out = {.object = (int)be16(row, 40), .actor = (int)be16(row, 44), .at = floats_at(row, 4), .scale = floats_at(row, 16)};
    for (size_t k = 0; k < 6; k++) {
        out.bounds[k] = be_half(row, 28 + 2 * k);
    }
    for (size_t k = 0; k < 4; k++) {
        out.turn.v[k] = s8(row, 47 + k);
    }
    return out;
}

static void read_walked(Archive *out, Bytes part, size_t number)
{
    BytesList parts = members(part);
    NEED(parts.count == 4, "level %zu holds no walked mesh", number);
    out->regions = table_rows(parts.items[0], 100, true);
    BytesList points = table_rows(parts.items[1], 16, true), faces = table_rows(parts.items[2], 20, true);
    out->points = mem(points.count, sizeof *out->points);
    out->point_count = points.count;
    for (size_t i = 0; i < 3 * points.count; i++) {
        out->points[i / 3].v[i % 3] = be32s(points.items[i / 3], 4 * (i % 3)) * FIXED;
    }
    NEED(faces.count, "level %zu has no walked triangle", number);
    out->triangles = mem(faces.count, sizeof *out->triangles);
    out->triangle_count = faces.count;
    for (size_t i = 0; i < faces.count; i++) {
        Bytes row = faces.items[i];
        Walked *t = &out->triangles[i];
        *t = (Walked){(int)be16(row, 0), (int)be16(row, 2), {(int)be16(row, 4), (int)be16(row, 6), (int)be16(row, 8)},
                      {(int)be16(row, 10), (int)be16(row, 12), (int)be16(row, 14)}};
        NEED((size_t)t->region < out->regions.count, "level %zu: a walked triangle names no region", number);
        for (int k = 0; k < 3; k++) {
            NEED((size_t)t->corner[k] < points.count, "level %zu: a walked triangle names no vertex", number);
            NEED(t->neighbour[k] == OPEN_EDGE || (size_t)t->neighbour[k] < faces.count, "level %zu: a triangle names no neighbour",
                 number);
        }
    }
}

static void read_cell(Archive *out, Bytes cell)
{
    if (plain(cell).size == 8) {
        return;
    }
    BytesList parts = members(cell);
    NEED(parts.count == 4, "a cell of the level holds %zu tables", parts.count);
    BytesList small = table_rows(parts.items[0], 28, true), large = table_rows(parts.items[1], 52, true),
              items = table_rows(parts.items[2], 32, true);
    for (size_t i = 0; i < small.count; i++) {
        PUSH(&out->scenery, compact(small.items[i]));
    }
    for (size_t i = 0; i < large.count; i++) {
        PUSH(&out->scenery, placed_free(large.items[i]));
    }
    for (size_t i = 0; i < items.count; i++) {
        Bytes row = items.items[i];
        PUSH(&out->pickups, (Thing){.object = (int)be16(row, 20), .actor = (int)be16(row, 28), .at = floats_at(row, 4),
                                    .radius = be_float(row, 16)});
    }
}

static void read_clouds(Archive *out, Bytes part)
{
    BytesList found = table_rows(part, 44, false);
    for (size_t i = 0; i < found.count; i++) {
        Bytes row = found.items[i];
        bool again = be16(row, 0) == 0xFFFF;
        for (size_t k = 0; k < i; k++) {
            again = again || same_bytes(found.items[k], row);
        }
        if (!again) {
            uint32_t dark = be32(row, 2) >> 8, light = be32(row, 5) >> 8;
            PUSH(&out->clouds, (CloudLayer){{(int)be16(row, 0), true, {light << 8 | 255, dark << 8 | 255}}, be_float(row, 20),
                                            u8(row, 40) / 255.0});
        }
    }
}

Archive turok2_archive(const Source *source, size_t number)
{
    Spans bank = layout_bank(&TUROK2, source, "levels");
    Span span = span_at(&bank, number, "level");
    BytesList parts = members(cut(source->data, span.start, span.end));
    NEED(parts.count == PARTS, "level %zu has %zu parts and not %d", number, parts.count, PARTS);
    Bytes name = plain(parts.items[8]);
    Archive out = {.name = text("%.*s", (int)name.size, (const char *)name.data), .light = plain(parts.items[0]),
                   .source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK2, "levels")},
                                         {"index", (int64_t)number})};
    read_walked(&out, parts.items[1], number);
    BytesList cells = members(parts.items[5]), instances = table_rows(parts.items[3], 40, true);
    for (size_t i = 0; i < cells.count; i++) {
        read_cell(&out, cells.items[i]);
    }
    for (size_t i = 0; i < instances.count; i++) {
        Bytes row = instances.items[i];
        int yaw = be16s(row, 36);
        PUSH(&out.instances, (Thing){.object = (int)be16(row, 28), .actor = (int)be16(row, 34), .at = floats_at(row, 4),
                                     .scale = floats_at(row, 16), .turn = yaw_quat(yaw), .yaw = yaw});
    }
    read_clouds(&out, parts.items[6]);
    return out;
}

/* The table is two leaves: the numbers of the scenes in order, then a row for each with its place, its turn and its level. */
Starts turok2_starts(const Source *source, int scene, size_t level)
{
    BytesList keys = rows(cut(source->data, WARP_KEYS, WARP_ROWS), 4), places = rows(cut(source->data, WARP_ROWS, WARP_END), WARP);
    NEED(keys.count == places.count, "the warp table has %zu numbers and %zu places", keys.count, places.count);
    Starts out = {.source = SOURCE_SPAN(source, WARP_KEYS, WARP_END, {"slot", 8})};
    for (size_t i = 0; i < keys.count; i++) {
        if (be32(keys.items[i], 0) == (uint32_t)scene) {
            Bytes row = places.items[i];
            NEED(be16(row, 16) == level, "the scene %d starts in level %u and not in %zu", scene, be16(row, 16), level);
            PUSH(&out, (Start){(int)i, floats_at(row, 0), be_float(row, 12)});
        }
    }
    NEED(out.count, "the warp table names no scene %d", scene);
    return out;
}

/* The mast of the sunken ship has a flat colour and no picture, which reads as a grey ramp from near by. It takes the timber of the hull. */
enum { SHIP = 155, MAST = 8, TIMBER = 588 };
static const double TEXELS = 0.16; /* for one unit of the ship, so a plank of 32 texels is 2 m long */

/* Lays the timber along the longest side of the mast. Its corners are still in the space of its node. */
static void clothe_mast(Batches *batches)
{
    size_t found = 0;
    for (size_t b = 0; b < batches->count; b++) {
        Batch *batch = &batches->items[b];
        if (batch->skin.texture != NO_TEXTURE || batch->corners[0].joint != MAST) {
            continue;
        }
        double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
        for (size_t i = 0; i < 3 * batch->corner_count; i++) {
            double value = batch->corners[i / 3].position.v[i % 3];
            low[i % 3] = fmin(low[i % 3], value);
            high[i % 3] = fmax(high[i % 3], value);
        }
        int along = high[1] - low[1] > high[0] - low[0] ? 1 : 0;
        along = high[2] - low[2] > high[along] - low[along] ? 2 : along;
        for (size_t i = 0; i < batch->corner_count; i++) {
            const double *at = batch->corners[i].position.v;
            batch->corners[i].uv[0] = (at[(along + 1) % 3] + at[(along + 2) % 3]) * TEXELS;
            batch->corners[i].uv[1] = at[along] * TEXELS;
        }
        batch->skin.texture = TIMBER;
        memset(batch->colour, 255, sizeof batch->colour);
        found++;
    }
    NEED(found == 1, "the ship has %zu masts without a picture and not one", found);
}

Cart cart_open(Pack *pack)
{
    const Source *source = pack->source;
    Cart out = {.source = source, .objects = layout_bank(&TUROK2, source, "objects"),
                .actors = members(cut(source->data, ACTORS_START, ACTORS_END)),
                .actor_source = SOURCE_SPAN(source, ACTORS_START, ACTORS_END, {"slot", 1}),
                .pictures = {.pack = pack, .bank = layout_bank(&TUROK2, source, "pictures"),
                             .slot = (int64_t)layout_slot(&TUROK2, "pictures")}};
    out.models = mem(out.objects.count, sizeof *out.models);
    for (size_t i = 0; i < out.pictures.bank.count; i++) {
        Span span = out.pictures.bank.items[i];
        if (n64_is_grey(cut(source->data, span.start, span.end))) {
            PUSH(&out.grey, (int)i);
        }
    }
    return out;
}

uint32_t cart_actor(const Cart *cart, int actor) { return be32(member(&cart->actors, (size_t)actor), 0); }

int cart_variation(const Cart *cart, int actor) { return n64_variation(member(&cart->actors, (size_t)actor), VARIATION); }

Platform cart_platform(const Cart *cart, int actor)
{
    Bytes record = member(&cart->actors, (size_t)actor);
    NEED(record.size == PLATFORM, "the platform actor %d holds %zu bytes and not %d", actor, record.size, PLATFORM);
    return (Platform){.rise = be_float(record, 0x40), .slide = be_float(record, 0x44), .angle = be_float(record, 0x48),
                      .seconds = be_float(record, 0x4C) / TICKS,
                      .rest = {be_float(record, 0x60) / TICKS, be_float(record, 0x64) / TICKS}};
}

const ObjectModel *cart_model(Cart *cart, int object)
{
    Span span = span_at(&cart->objects, (size_t)object, "object");
    ObjectModel *out = &cart->models[object];
    if (out->source) {
        return out;
    }
    out->source = SOURCE_SPAN(cart->source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK2, "objects")},
                              {"index", object});
    BytesList parts = members(cut(cart->source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    BytesList blocks = members(member(&geometry, 0));
    if (!blocks.count || plain(blocks.items[0]).size == 8) {
        return out;
    }
    N64Vertices block = n64_vertices(plain(blocks.items[0]), true);
    BytesList variants = members(member(&geometry, 2)), commands = members(member(&variants, 0));
    out->batches = n64_batches(&block, &commands, TUROK2.flag_word, TUROK2.colour_word, &cart->grey);
    if (object == SHIP) {
        clothe_mast(&out->batches);
    }
    if (plain(member(&parts, 2)).size > 8) { /* a set of clips */
        BytesList nodes = members(member(&geometry, 3)), clips = members(member(&parts, 2)), clip = members(member(&clips, 0));
        int *parents = mem(nodes.count, sizeof *parents);
        for (size_t i = 0; i < nodes.count; i++) {
            BytesList node = members(nodes.items[i]);
            unsigned parent = u8(plain(member(&node, 1)), 100);
            parents[i] = parent == 0xFF ? -1 : (int)parent;
        }
        size_t joints;
        const Place *rest = n64_rest(plain(member(&clip, 2)), &joints);
        NEED(joints == nodes.count, "object %d places %zu of its %zu nodes", object, joints, nodes.count);
        level_pose(&out->batches, world_of(parents, rest, joints), joints);
    }
    return out;
}
