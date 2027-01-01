/* The cartridge tables of a Turok 2 level archive and of the objects, actors and textures that it names.
 *
 * A level archive is a set of 9 parts. Part 0 is the light block, part 1 the walked mesh with its region records, part 3 the instances,
 * part 4 the grid, part 5 the grid cells and part 8 the name. A cell holds four tables: compact scenery, free scenery, pickups
 * and light volumes. Every table lies in byte planes, but those of the grid. The walked mesh is the ground
 * that the game moves on, as in Turok 1. The scenery has no collision of its own. */
#include <math.h>

#include "games/turok2/turok2.h"

enum { PARTS = 9, NEGATIVE_X = 16, NEGATIVE_Z = 32, VARIATION = 18 };
enum { HEIGHT = 0x1C };       /* of a prop, in the record of its actor */
static const double FIXED = 0.029296875; /* source units for one step of a vertex of the walked mesh */
static const double LENGTH = 2.384185791015625e-05, ANGLE = 9.313225746154785e-09; /* source units and radians of a step of a light volume */
static const double SHARE = 9.313225746154785e-10, COLOUR = 2.3748725652694702e-06; /* the same for its shares and its colour */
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

static Vec steps_at(Bytes row, size_t at, double step)
{
    return (Vec){{be32s(row, at) * step, be32s(row, at + 4) * step, be32s(row, at + 8) * step}};
}

LightVolume turok2_light_volume(Bytes row)
{
    LightVolume out = {.row = row, .shape = (int)u8(row, 0x2F), .dark = u8(row, 0x37), .at = steps_at(row, 0, LENGTH),
                       .size = steps_at(row, 0x18, LENGTH), .turn = steps_at(row, 0x0C, ANGLE), .edge = be32s(row, 0x24) * SHARE,
                       .flat = be32s(row, 0x28) * SHARE};
    NEED(out.shape < LIGHT_SHAPES, "a light volume has the unknown shape %d", out.shape);
    out.flickers = u8(row, 0x3B);
    for (size_t k = 0; k < 3; k++) {
        /* A ball takes only squares and products of two of its own ways, so the sign of a side drops out. */
        NEED(out.size.v[k] >= 0 || out.shape == LIGHT_BALL, "a light volume that is no ball has a negative size");
        out.colour.v[k] = be32(row, 0x3C + 4 * k) * COLOUR;
    }
    return out;
}

/* Adds a volume to those of the level, unless another cell named it before. */
static void add_once(LightVolumes *all, LightVolume volume)
{
    for (size_t i = 0; i < all->count; i++) {
        if (!memcmp(all->items[i].row.data, volume.row.data, volume.row.size)) {
            return;
        }
    }
    PUSH(all, volume);
}

const LightVolumes *turok2_cell(Archive *out, Bytes cell)
{
    if (plain(cell).size == 8) {
        return nullptr;
    }
    BytesList parts = members(cell);
    NEED(parts.count == 4, "a cell of the level holds %zu tables", parts.count);
    BytesList small = table_rows(parts.items[0], 28, true), large = table_rows(parts.items[1], 52, true),
              items = table_rows(parts.items[2], 32, true), volumes = table_rows(parts.items[3], 72, true);
    LightVolumes *lights = mem(1, sizeof *lights);
    for (size_t i = 0; i < volumes.count; i++) {
        LightVolume volume = turok2_light_volume(volumes.items[i]);
        if (!volume.size.v[0] || !volume.size.v[1] || !volume.size.v[2]) {
            add_once(&out->flat, volume);
            continue;
        }
        PUSH(lights, volume);
        add_once(&out->lights, volume);
    }
    size_t first = out->scenery.count;
    for (size_t i = 0; i < small.count; i++) {
        PUSH(&out->scenery, compact(small.items[i]));
    }
    for (size_t i = 0; i < large.count; i++) {
        PUSH(&out->scenery, placed_free(large.items[i]));
    }
    for (size_t i = first; i < out->scenery.count; i++) {
        out->scenery.items[i].lights = lights;
    }
    for (size_t i = 0; i < items.count; i++) {
        Bytes row = items.items[i];
        PUSH(&out->pickups, (Thing){.object = (int)be16(row, 20), .actor = (int)be16(row, 28), .at = floats_at(row, 4),
                                    .radius = be_float(row, 16)});
    }
    return lights;
}

/* Gives the cells that hold tables their rectangles: the fifth member of part 4 has one row of 20 bytes for each cell of the grid, the
 * low x and z, the high x and z, and a word that is set for a cell the game leaves out. */
static void read_grid(Archive *out, Bytes grid, const BytesList *cells, size_t number)
{
    BytesList parts = members(grid);
    NEED(parts.count == 5, "level %zu holds %zu tables of its grid", number, parts.count);
    BytesList rects = table_rows(parts.items[4], 20, false);
    NEED(rects.count == cells->count, "level %zu has %zu rectangles for %zu cells", number, rects.count, cells->count);
    for (size_t i = 0; i < cells->count; i++) {
        const LightVolumes *lights = turok2_cell(out, cells->items[i]);
        Bytes row = rects.items[i];
        if (lights && !be32(row, 16)) {
            PUSH(&out->cells, (Cell){be_float(row, 0), be_float(row, 4), be_float(row, 8), be_float(row, 12), lights});
        }
    }
}

void turok2_own_colours(N64Vertices *block, Bytes part, size_t blocks)
{
    if (part.size <= 8) {
        return;
    }
    BytesList sets = members(part);
    NEED(sets.count == blocks, "an object has %zu colour tables for %zu vertex blocks", sets.count, blocks);
    BytesList colours = table(plain(member(&sets, 0)), 4, false, 0);
    NEED(colours.count == block->count, "an object has %zu colours for %zu vertices", colours.count, block->count);
    for (size_t i = 0; i < colours.count; i++) {
        NEED(!u8(colours.items[i], 0), "a colour of an object does not start with zero");
        for (size_t k = 0; k < 3; k++) {
            block->items[i].added[k] = 2 * s8(colours.items[i], 1 + k);
        }
    }
}

double actor_middle(Bytes record)
{
    static const double DOOR = 51.2;
    switch (be32(record, 0)) {
    case ACTOR_PLATFORM:
        return 0;
    case ACTOR_DOOR:
        return DOOR;
    case ACTOR_PROP:
        return be_float(record, HEIGHT) / 2;
    default:
        return 0; /* no other one is drawn */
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
    Span cast = layout_span(&TUROK2, source, "actors");
    BytesList actors = members(cut(source->data, cast.start, cast.end));
    read_grid(&out, parts.items[4], &cells, number);
    for (size_t i = 0; i < instances.count; i++) {
        Bytes row = instances.items[i];
        int yaw = be16s(row, 36);
        PUSH(&out.instances, (Thing){.object = (int)be16(row, 28), .actor = (int)be16(row, 34), .at = floats_at(row, 4),
                                     .scale = floats_at(row, 16), .turn = yaw_quat(yaw), .yaw = yaw, .whole = true,
                                     .middle = actor_middle(member(&actors, be16(row, 34)))});
    }
    return out;
}

Starts turok2_starts(const Warps *warps, int scene, size_t level)
{
    Starts out = {0};
    for (size_t i = 0; i < warps->count; i++) {
        const Warp *warp = &warps->items[i];
        if (warp->key == scene) {
            NEED(warp->level == level, "the scene %d starts in level %zu and not in %zu", scene, warp->level, level);
            PUSH(&out, (Start){(int)i, warp->at, warp->yaw});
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

/* The vertices of an object that take light, in the order of its block. Each has the node of a corner that draws it, or the first. */
static Batch lit_vertices(const N64Vertices *block, const Batches *batches)
{
    int *joints = mem(block->count + 1, sizeof *joints);
    for (size_t b = 0; b < batches->count; b++) {
        for (size_t i = 0; i < batches->items[b].corner_count; i++) {
            const Corner *corner = &batches->items[b].corners[i];
            joints[corner->vertex] = corner->joint;
        }
    }
    Batch out = {.corners = mem(block->count + 1, sizeof *out.corners)};
    for (size_t i = 0; i < block->count; i++) {
        const N64Vertex *vertex = &block->items[i];
        if (vertex->flags & VERTEX_KEEPS_COLOUR) {
            continue;
        }
        Corner *corner = &out.corners[out.corner_count++];
        corner->joint = joints[i];
        for (int k = 0; k < 3; k++) {
            corner->position.v[k] = vertex->position[k];
            corner->normal.v[k] = vertex->normal[k];
        }
    }
    return out;
}

Cart cart_open(Pack *pack)
{
    const Source *source = pack->source;
    const Span actors = layout_span(&TUROK2, source, "actors");
    Cart out = {.source = source, .objects = layout_bank(&TUROK2, source, "objects"),
                .actors = members(cut(source->data, actors.start, actors.end)),
                .actor_source = SOURCE_SPAN(source, actors.start, actors.end, {"slot", 1}),
                .pictures = {.pack = pack, .bank = layout_bank(&TUROK2, source, "pictures"),
                             .slot = (int64_t)layout_slot(&TUROK2, "pictures")}};
    out.models = mem(out.objects.count, sizeof *out.models);
    out.lit = mem(out.objects.count, sizeof *out.lit);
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

const ObjectModel *cart_model(Cart *cart, int object)
{
    Span span = span_at(&cart->objects, (size_t)object, "object");
    ObjectModel *out = &cart->models[object];
    if (out->source) {
        return out;
    }
    /* The model is kept once all of it is read, so that a refusal refuses it again for the next level. */
    ObjectModel read = {0};
    read.source = SOURCE_SPAN(cart->source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK2, "objects")},
                              {"index", object});
    BytesList parts = members(cut(cart->source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    BytesList blocks = members(member(&geometry, 0));
    if (!blocks.count || plain(blocks.items[0]).size == 8) {
        *out = read;
        return out;
    }
    N64Vertices block = n64_vertices(plain(blocks.items[0]), true);
    turok2_own_colours(&block, plain(member(&geometry, 1)), blocks.count);
    BytesList variants = members(member(&geometry, 2)), commands = members(member(&variants, 0));
    read.batches = n64_batches(&block, &commands, TUROK2.flag_word, TUROK2.colour_word, &cart->grey);
    for (size_t b = 0; b < read.batches.count; b++) {
        for (size_t i = 0; i < read.batches.items[b].corner_count; i++) {
            Corner *corner = &read.batches.items[b].corners[i];
            if (corner->flags & VERTEX_KEEPS_COLOUR) {
                corner->normal = (Vec){0}; /* its bytes are a colour, so the faces give its normal */
            }
        }
    }
    Batch lit = lit_vertices(&block, &read.batches);
    if (object == SHIP) {
        clothe_mast(&read.batches);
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
        const Place *world = world_of(parents, rest, joints);
        level_pose(&read.batches, world, joints);
        level_pose(&(Batches){.items = &lit, .count = 1}, world, joints);
    }
    cart->lit[object] = lit;
    *out = read;
    return out;
}
