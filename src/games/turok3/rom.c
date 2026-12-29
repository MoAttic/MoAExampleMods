/* The cartridge tables of a Turok 3 level archive and of the objects and actors that it places.
 *
 * A level archive is a set of 15 parts. Part 3 holds the instances, part 5 a set of grid cells, part 9 the nav points and part 10 the nav
 * links. A cell holds five tables: the second one places scenery and the third one pickups. The others are not read. The triangles of
 * part 1 are region planes, some of them inside lift shafts, so the walked level comes from part 4 of the placed objects. They do say where
 * liquid stands and where a floor throws a fighter. */
#include <math.h>

#include "games/turok3/turok3.h"

enum {
    PARTS = 15,
    ACTORS_START = 0x016FFD4C, /* one packed set */
    ACTORS_END = 0x017041DC,
    HIDDEN = 0x1000, /* the flag of an actor that the game leaves out when it lists what to draw. Level makers stretched crates and beams
                        into walls that a player can not see */
    VARIATION = 22,  /* the variation byte of an actor, one word further than in Turok 2 */
    TICKS = 15,      /* actor times are counted in fifteenths of a second */
    REGION = 136,    /* bytes of a region record */
    CLIMB = 0x10000000, /* the flag of a collision surface that a fighter climbs, the same bit as in Rage Wars */
    WET = 1,            /* the flag of a region plane under liquid, the same bit as in Turok 2 */
    HURTS = 0x400000,   /* the flag of a region whose liquid does damage */
};

/* The rows of one table. An empty one is an 8 byte marker. */
static BytesList table_rows(Bytes part, size_t stride, bool planes)
{
    part = plain(part);
    return part.size == 8 ? (BytesList){0} : table(part, stride, planes, 0);
}

static Vec floats_at(Bytes row, size_t at) { return (Vec){{be_float(row, at), be_float(row, at + 4), be_float(row, at + 8)}}; }

static void read_cell(Archive *out, Bytes cell)
{
    if (plain(cell).size == 8) {
        return;
    }
    BytesList parts = members(cell);
    NEED(parts.count == 5, "a cell of the level holds %zu tables", parts.count);
    BytesList scenery = table_rows(parts.items[1], 56, true), items = table_rows(parts.items[2], 32, true);
    for (size_t i = 0; i < scenery.count; i++) {
        Bytes row = scenery.items[i];
        Thing thing = {.object = (int)be16(row, 0x28), .actor = (int)be16(row, 0x2C), .at = floats_at(row, 4),
                       .scale = floats_at(row, 16)};
        for (size_t k = 0; k < 6; k++) {
            thing.bounds[k] = be_half(row, 0x1C + 2 * k);
        }
        for (size_t k = 0; k < 4; k++) {
            thing.turn.v[k] = s8(row, 0x2F + k);
        }
        PUSH(&out->scenery, thing);
    }
    for (size_t i = 0; i < items.count; i++) {
        Bytes row = items.items[i];
        PUSH(&out->pickups, (Thing){.object = (int)be16(row, 0x14), .actor = (int)be16(row, 0x1C), .at = floats_at(row, 4),
                                    .radius = be_float(row, 16)});
    }
}

/* The places of a region plane are whole steps of this many source units. */
static const double PLANE_STEP = 0.029296875;

static void read_pools(Archive *out, const BytesList *walked)
{
    BytesList corners = table_rows(member(walked, 1), 16, true), planes = table_rows(member(walked, 2), 20, true);
    for (size_t i = 0; i < planes.count; i++) {
        Bytes row = planes.items[i];
        if (!(be16(row, 2) & WET)) {
            continue;
        }
        Pool pool = {.region = be16(row, 0), .top = -INFINITY};
        NEED(pool.region < out->regions.count, "a region plane names the region %zu of %zu", pool.region, out->regions.count);
        for (size_t k = 0; k < 3; k++) {
            size_t corner = be16(row, 4 + 2 * k);
            NEED(corner < corners.count, "a region plane names no corner");
            pool.x[k] = PLANE_STEP * (int32_t)be32(corners.items[corner], 0);
            pool.z[k] = PLANE_STEP * (int32_t)be32(corners.items[corner], 8);
            pool.top = fmax(pool.top, PLANE_STEP * (int32_t)be32(corners.items[corner], 12));
        }
        Bytes region = out->regions.items[pool.region];
        pool.damage = be32(region, 0x48) & HURTS ? be16(region, 0x54) : 0;
        PUSH(&out->pools, pool);
    }
}

static Vec plane_corner(const BytesList *corners, Bytes plane, size_t k)
{
    size_t corner = be16(plane, 4 + 2 * k);
    NEED(corner < corners->count, "a region plane names no corner");
    Bytes row = corners->items[corner];
    return level_metres((Vec){{PLANE_STEP * be32s(row, 0), PLANE_STEP * be32s(row, 4), PLANE_STEP * be32s(row, 8)}}, TUROK3_METRES);
}

/* The program throws from a region with the one flag and without the other. */
static void read_throws(Archive *out, const BytesList *walked)
{
    enum { FLAGS = 0x54, THROWS = 0x1000, STATE = 0x48, OFF = 0x800, TO = 0x38, BULGE = 0x44 };
    BytesList corners = table_rows(member(walked, 1), 16, true), planes = table_rows(member(walked, 2), 20, true);
    for (size_t r = 0; r < out->regions.count; r++) {
        Bytes region = out->regions.items[r];
        if (!(be32(region, FLAGS) & THROWS) || be32(region, STATE) & OFF) {
            continue;
        }
        Throw throw = {.floor = pad_floor(), .to = floats_at(region, TO), .bulge = be_float(region, BULGE)};
        for (size_t i = 0; i < planes.count; i++) {
            if (be16(planes.items[i], 0) == r) {
                const Vec corner[] = {plane_corner(&corners, planes.items[i], 0), plane_corner(&corners, planes.items[i], 1),
                                      plane_corner(&corners, planes.items[i], 2)};
                pad_floor_add(&throw.floor, corner);
            }
        }
        PUSH(&out->throws, throw);
    }
}

Archive turok3_archive(const Source *source, int number)
{
    Spans bank = layout_bank(&TUROK3, source, "levels");
    Span span = span_at(&bank, (size_t)number, "level");
    BytesList parts = members(cut(source->data, span.start, span.end));
    NEED(parts.count == PARTS, "level %d has %zu parts and not %d", number, parts.count, PARTS);
    Archive out = {.source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK3, "levels")},
                                         {"index", number})};
    BytesList walked = members(parts.items[1]), cells = members(parts.items[5]), instances = table_rows(parts.items[3], 40, true);
    BytesList points = table_rows(parts.items[9], 48, false), links = table_rows(parts.items[10], 6, false);
    out.regions = table_rows(member(&walked, 0), REGION, true);
    read_pools(&out, &walked);
    read_throws(&out, &walked);
    for (size_t i = 0; i < cells.count; i++) {
        read_cell(&out, cells.items[i]);
    }
    for (size_t i = 0; i < instances.count; i++) {
        Bytes row = instances.items[i];
        PUSH(&out.instances, (Thing){.object = (int)be16(row, 0x1C), .actor = (int)be16(row, 0x22), .at = floats_at(row, 4),
                                     .scale = floats_at(row, 16), .yaw = be16s(row, 0x24)});
    }
    out.points = mem(points.count, sizeof *out.points);
    out.point_count = points.count;
    for (size_t i = 0; i < points.count; i++) {
        out.points[i] = floats_at(points.items[i], 0);
    }
    out.links = mem(links.count, sizeof *out.links);
    out.link_count = links.count;
    for (size_t i = 0; i < links.count; i++) {
        out.links[i] = (NavPointLink){(int)be16(links.items[i], 0), (int)be16(links.items[i], 2), (int)u8(links.items[i], 4)};
    }
    return out;
}

Actors actors_read(const Source *source)
{
    return (Actors){members(cut(source->data, ACTORS_START, ACTORS_END)), SOURCE_SPAN(source, ACTORS_START, ACTORS_END, {"slot", 1})};
}

Actor actor_at(const Actors *actors, int number)
{
    Bytes record = member(&actors->records, (size_t)number);
    Actor out = {.type = be32(record, 0), .hidden = be32(record, 4) & HIDDEN};
    if (out.type == ACTOR_PLATFORM) {
        NEED(record.size == 120, "platform actor %d holds %zu bytes and not 120", number, record.size);
        out.word = be32(record, 0x3C);
        out.rise = be_float(record, 0x44);
        out.slide = be_float(record, 0x48);
        out.seconds = be_float(record, 0x50) / TICKS;
        out.delays[0] = be_float(record, 0x64) / TICKS;
        out.delays[1] = be_float(record, 0x68) / TICKS;
    }
    return out;
}

int actor_variation(const Actors *actors, int number) { return n64_variation(member(&actors->records, (size_t)number), VARIATION); }

static Triangles read_solid(Bytes part, int object)
{
    static const uint8_t none[8] = {0xFF, 0xFF, 0xFF, 0xFF}; /* the one leaf of an object without collision */
    BytesList poses = members(part);
    NEED(poses.count == 1, "object %d has %zu collision poses and is no still scenery", object, poses.count);
    BytesList leaves = members(poses.items[0]);
    Triangles out = {0};
    if (leaves.count == 1 && same_bytes(leaves.items[0], (Bytes){none, sizeof none})) {
        return out;
    }
    NEED(leaves.count == 7, "object %d has %zu collision leaves and not 7", object, leaves.count);
    size_t points = be32(leaves.items[5], 0), faces = be32(leaves.items[6], 0);
    for (size_t i = 0; i < faces; i++) {
        uint32_t flags = be32(leaves.items[3], 4 * (size_t)be16(leaves.items[1], 16 * i + 6));
        Triangle triangle = {.surface = flags & CLIMB ? SURFACE_CLIMB : SURFACE_GROUND};
        for (size_t k = 0; k < 3; k++) {
            size_t point = be16(leaves.items[1], 16 * i + 2 * k);
            NEED(point < points, "a collision face of object %d names no vertex", object);
            triangle.corner[k] = floats_at(leaves.items[2], 12 * point);
        }
        PUSH(&out, triangle);
    }
    return out;
}

/* Moves the vertices to where their nodes stand in the start of the first clip. An object without clips has no offsets. */
static void stand(SolidModel *out, const BytesList *mesh, Bytes animations, int object)
{
    if (plain(animations).size == 8) {
        return;
    }
    Bytes nodes = plain(member(mesh, 4));
    size_t stride = be32(nodes, 0), count = be32(nodes, 4), joints;
    int *parents = mem(count, sizeof *parents);
    for (size_t i = 0; i < count; i++) {
        unsigned parent = u8(nodes, 8 + i * stride + 100);
        parents[i] = parent == 0xFF ? -1 : (int)parent;
    }
    BytesList clips = members(animations), clip = members(member(&clips, 0));
    const Place *rest = n64_rest(plain(member(&clip, 2)), &joints);
    NEED(joints == count, "object %d places %zu of its %zu nodes", object, joints, count);
    const Place *pose = world_of(parents, rest, count);
    for (size_t i = 0; i < count && out->solid.count; i++) {
        const double *at = pose[i].at.v;
        NEED(fabs(at[0]) <= 0.5 && fabs(at[1]) <= 0.5 && fabs(at[2]) <= 0.5 && fabs(pose[i].turn.v[3]) >= 0.999,
             "object %d has collision and a moved rest pose, a pair that is not proved", object);
    }
    level_pose(&out->model.batches, pose, count);
}

Ints grey_pictures(const Source *source)
{
    Spans bank = layout_bank(&TUROK3, source, "pictures");
    Ints out = {0};
    for (size_t i = 0; i < bank.count; i++) {
        Span span = span_at(&bank, i, "texture");
        if (n64_is_grey(cut(source->data, span.start, span.end))) {
            PUSH(&out, (int)i);
        }
    }
    return out;
}

SolidModel solid_model_read(const Source *source, int object, const Ints *grey)
{
    Spans bank = layout_bank(&TUROK3, source, "objects");
    Span span = span_at(&bank, (size_t)object, "object");
    BytesList parts = members(cut(source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    BytesList mesh = members(member(&geometry, 0)), commands = members(member(&geometry, 1));
    N64Vertices block = n64_vertices(plain(member(&mesh, 0)), TUROK3.planes);
    SolidModel out = {.solid = read_solid(member(&parts, 4), object)};
    out.model.source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK3, "objects")}, {"index", object});
    out.model.batches = n64_batches(&block, &commands, TUROK3.flag_word, TUROK3.colour_word, grey);
    stand(&out, &mesh, member(&parts, 2), object);
    return out;
}
