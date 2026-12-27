/* The still pieces and the light volumes of a level. */
#include <math.h>

#include "games/ragewars/ragewars.h"

enum {
    PACKED = 28,
    FREE = 52,
    VOLUME = 76,
    PARTS_OF_SECTOR = 5,
};
static const unsigned HIDDEN = 0x40;       /* the flag of a piece that the game never draws */
static const double HEIGHT = 5.119999886; /* world units of one step of a packed height */
static const double BOX = 10.23999977;    /* world units of one step of a packed box */
/* The steps of the numbers of a light volume: distances, angles, shares and colours. */
static const double FAR = 2.38418579e-05, SMALL = 9.31322575e-09, SHARE = 2 * 4.65661287e-10, TINT = 2.37487257e-06;

BytesList rage_directory(Bytes data)
{
    NEED(data.size >= 4, "a pack directory has no count");
    size_t count = le32(data, 0);
    NEED(count <= data.size / 4 && 8 + 4 * count <= data.size, "a pack directory of %zu bytes does not hold %zu parts", data.size, count);
    BytesList out = {.items = mem(count, sizeof *out.items), .count = count};
    size_t start = le32(data, 4);
    NEED(start >= 8 + 4 * count, "the parts of a pack directory do not follow each other");
    for (size_t i = 0; i < count; i++) {
        size_t end = le32(data, 8 + 4 * i);
        NEED(end >= start && end <= data.size, "the parts of a pack directory do not follow each other");
        out.items[i] = cut(data, start, end);
        start = end;
    }
    return out;
}

/* The records of a part, whose bytes are stored one plane after the other. */
static BytesList records(Bytes part, size_t size)
{
    NEED(part.size >= 8, "a record part has no header");
    size_t stride = le32(part, 0), count = le32(part, 4);
    if (!count) {
        return (BytesList){0};
    }
    NEED(stride == size && count <= (part.size - 8) / size, "a part of %zu bytes holds no %zu records of %zu bytes, it says %zu", part.size,
         count, size, stride);
    uint8_t *bytes = mem(count, size);
    BytesList out = {.items = mem(count, sizeof *out.items), .count = count};
    for (size_t i = 0; i < count; i++) {
        for (size_t k = 0; k < size; k++) {
            bytes[i * size + k] = part.data[8 + k * count + i];
        }
        out.items[i] = (Bytes){bytes + i * size, size};
    }
    return out;
}

static int32_t le32s(Bytes bytes, size_t at) { return (int32_t)le32(bytes, at); }

/* The game scales the three columns of the turn and then swaps the second and the third. */
static Matrix swapped(const double turn[3][3], Vec scale, Vec place)
{
    Matrix out;
    for (int r = 0; r < 3; r++) {
        out.v[r][0] = turn[r][0] * scale.v[0];
        out.v[r][1] = turn[r][2] * scale.v[2];
        out.v[r][2] = turn[r][1] * scale.v[1];
        out.v[r][3] = place.v[r];
    }
    return out;
}

static RagePiece packed_piece(Bytes record, double spacing)
{
    static const double quarters[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}}; /* sine and cosine of the quarter turns about +y */
    unsigned bits = u8(record, 24);
    double scale = le_float(record, 4), s = quarters[bits & 3U][0], c = quarters[bits & 3U][1];
    Vec place = {{u8(record, 25) * spacing * (bits & 0x10U ? -1 : 1), (int16_t)le16(record, 16) * HEIGHT,
                  u8(record, 26) * spacing * (bits & 0x20U ? -1 : 1)}};
    RagePiece out = {.object = (int)le16(record, 8), .actor = (int)le16(record, 14), .hidden = le16(record, 12) & HIDDEN};
    for (size_t k = 0; k < 3; k++) {
        out.low.v[k] = place.v[k] + s8(record, 18 + 2 * k) * BOX - 0.5;
        out.high.v[k] = place.v[k] + s8(record, 19 + 2 * k) * BOX + 0.5;
    }
    out.matrix = swapped((const double[3][3]){{c, 0, s}, {0, 1, 0}, {-s, 0, c}}, (Vec){{scale, scale, scale}}, place);
    return out;
}

static RagePiece free_piece(Bytes record)
{
    Vec place, scale;
    Quat quat;
    RagePiece out = {.object = (int)le16(record, 40), .actor = (int)le16(record, 44), .hidden = u8(record, 46) & HIDDEN};
    for (size_t k = 0; k < 3; k++) {
        place.v[k] = le_float(record, 4 + 4 * k);
        scale.v[k] = le_float(record, 16 + 4 * k);
        out.low.v[k] = place.v[k] + float_of((uint32_t)le16(record, 28 + 2 * k) << 16U) - 0.5;
        out.high.v[k] = place.v[k] + float_of((uint32_t)le16(record, 34 + 2 * k) << 16U) + 0.5;
    }
    for (size_t k = 0; k < 4; k++) {
        quat.v[k] = s8(record, 47 + k);
    }
    double x = quat.v[0], y = quat.v[1], z = quat.v[2], w = quat.v[3], length = x * x + y * y + z * z + w * w, n = 2 / length;
    NEED(length > 0, "a piece has no turn");
    const double turn[3][3] = {{1 - n * (y * y + z * z), n * (x * y - z * w), n * (x * z + y * w)},
                               {n * (x * y + z * w), 1 - n * (x * x + z * z), n * (y * z - x * w)},
                               {n * (x * z - y * w), n * (y * z + x * w), 1 - n * (x * x + y * y)}};
    out.matrix = swapped(turn, scale, place);
    return out;
}

Vec matrix_way(const Matrix *matrix, Vec way)
{
    Vec out;
    for (int r = 0; r < 3; r++) {
        out.v[r] = matrix->v[r][0] * way.v[0] + matrix->v[r][1] * way.v[1] + matrix->v[r][2] * way.v[2];
    }
    return out;
}

typedef struct {
    double v[3][3];
} Turn;

/* The turn of the game about x, y or z. */
static Turn axis_turn(int axis, double angle)
{
    static const int others[3][2] = {{1, 2}, {2, 0}, {0, 1}};
    int a = others[axis][0], b = others[axis][1];
    Turn out = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    out.v[a][a] = out.v[b][b] = cos(angle);
    out.v[b][a] = sin(angle);
    out.v[a][b] = -out.v[b][a];
    return out;
}

static Turn times(Turn a, Turn b)
{
    Turn out = {0};
    for (int k = 0; k < 27; k++) {
        out.v[k / 9][k / 3 % 3] += a.v[k / 9][k % 3] * b.v[k % 3][k / 3 % 3];
    }
    return out;
}

/* Reads a light volume. One that is flat holds no point, so it lights nothing and is none. */
static bool read_volume(Bytes record, RageVolume *out)
{
    double at[3], angle[3], wide[3];
    for (size_t k = 0; k < 3; k++) {
        at[k] = le32s(record, 4 * k) * FAR;
        angle[k] = le32s(record, 12 + 4 * k) * SMALL;
        wide[k] = le32s(record, 24 + 4 * k) * FAR;
        out->colour.v[k] = le32(record, 60 + 4 * k) * TINT;
    }
    out->falloff = le32s(record, 36) * SHARE;
    out->least = le32s(record, 40) * SHARE;
    out->shape = (int)(le32(record, 44) & 0xFFU);
    out->darkens = le32(record, 52) & 0xFFU;
    out->chosen = le32(record, 72) & 0xFFU;
    if (out->shape == VOLUME_BLOCK) {
        Turn down = times(axis_turn(1, angle[1]), axis_turn(2, angle[0]));
        out->axis = (Vec){{-down.v[0][1], -down.v[1][1], -down.v[2][1]}};
        angle[0] = angle[1] = angle[2] = 0;
    }
    if (wide[0] == 0 || wide[1] == 0 || wide[2] == 0) {
        return false;
    }
    Turn about = times(axis_turn(0, angle[0]), times(axis_turn(1, angle[1]), axis_turn(2, angle[2])));
    for (int k = 0; k < 3; k++) {
        double reach = fabs(about.v[k][0] * wide[0]) + fabs(about.v[k][1] * wide[1]) + fabs(about.v[k][2] * wide[2]);
        out->low.v[k] = at[k] - reach;
        out->high.v[k] = at[k] + reach;
        double *row = out->into.v[k];
        for (int r = 0; r < 3; r++) {
            row[r] = about.v[r][k] / wide[k];
        }
        row[3] = -(row[0] * at[0] + row[1] * at[1] + row[2] * at[2]);
    }
    return true;
}

/* The number of a piece in its sector. The game takes off one of three marks, the largest that fits. */
static int own_number(int stored)
{
    for (int mark = 6000; mark > 0; mark -= 2000) {
        if (stored >= mark) {
            return stored - mark;
        }
    }
    return stored;
}

/* The pieces that each light volume lights. The game walks the lists from the last one, so the first volume has the last list. */
static void read_members(Bytes part, RageVolume *volumes, size_t count)
{
    BytesList lists = part.size >= 4 ? rage_directory(part) : (BytesList){0};
    NEED(!lists.count || lists.count == count, "%zu light volumes have %zu member lists", count, lists.count);
    for (size_t i = 0; i < lists.count; i++) {
        Bytes list = lists.items[lists.count - 1 - i];
        size_t size = list.size >= 2 ? be16(list, 0) : 0;
        NEED(!size || 2 + 2 * size <= list.size, "a member list of a light volume ends early");
        for (size_t k = 0; k < size; k++) {
            PUSH(&volumes[i].members, own_number(be16s(list, 2 + 2 * k)));
        }
    }
}

/* A sector without parts is empty space. */
static RageSector read_sector(Bytes data, double spacing)
{
    BytesList parts = rage_directory(data);
    RageSector out = {0};
    if (!parts.count) {
        return out;
    }
    NEED(parts.count == PARTS_OF_SECTOR, "a sector has %zu parts and not %d", parts.count, PARTS_OF_SECTOR);
    BytesList near = records(parts.items[0], PACKED), loose = records(parts.items[1], FREE), lamps = records(parts.items[3], VOLUME);
    out.pieces = mem(near.count + loose.count, sizeof *out.pieces);
    for (size_t i = 0; i < near.count; i++) {
        out.pieces[out.piece_count++] = packed_piece(near.items[i], spacing);
    }
    for (size_t i = 0; i < loose.count; i++) {
        out.pieces[out.piece_count++] = free_piece(loose.items[i]);
    }
    RageVolume *all = mem(lamps.count, sizeof *all);
    bool *flat = mem(lamps.count, sizeof *flat), chosen = false;
    for (size_t i = 0; i < lamps.count; i++) {
        flat[i] = !read_volume(lamps.items[i], &all[i]);
        chosen = chosen || all[i].chosen;
    }
    if (chosen) {
        read_members(parts.items[4], all, lamps.count);
    }
    out.volumes = mem(lamps.count, sizeof *out.volumes);
    for (size_t i = 0; i < lamps.count; i++) {
        if (!flat[i]) {
            out.volumes[out.volume_count++] = all[i];
        }
    }
    return out;
}

RageSector *rage_sectors(Bytes info, Bytes index, size_t *count)
{
    double spacing = le_float(info, 0);
    NEED(isfinite(spacing) && spacing > 0, "%g is no grid distance", spacing);
    BytesList parts = rage_directory(index);
    RageSector *out = mem(parts.count, sizeof *out);
    for (size_t i = 0; i < parts.count; i++) {
        out[i] = read_sector(parts.items[i], spacing);
    }
    *count = parts.count;
    return out;
}
