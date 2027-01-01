#include "core/image.h"
#include "core/n64gfx.h"

#include <math.h>
#include <stdlib.h>

#include "core/number.h"

enum { SLOTS = 32, REFILL = 16, GREY = 3 };

bool same_skin(Skin a, Skin b) { return !skin_order(a, b); }

static int order(uint32_t a, uint32_t b) { return (a > b) - (a < b); }

int skin_order(Skin a, Skin b)
{
    if (a.texture != b.texture) {
        return a.texture < b.texture ? -1 : 1;
    }
    if (a.tinted != b.tinted) {
        return a.tinted ? 1 : -1;
    }
    if (!a.tinted) {
        return 0;
    }
    int light = order(a.tint.light, b.tint.light);
    return light ? light : order(a.tint.dark, b.tint.dark);
}

N64Vertices n64_vertices(Bytes block, bool planes)
{
    BytesList found = table(block, 16, planes, 0);
    NEED(block.size == 8 + 16 * found.count, "a vertex block of %zu rows does not fit %zu bytes", found.count, block.size);
    N64Vertices out = {.items = mem(found.count, sizeof *out.items), .count = found.count};
    for (size_t i = 0; i < found.count; i++) {
        Bytes row = found.items[i];
        N64Vertex *vertex = &out.items[i];
        for (size_t k = 0; k < 3; k++) {
            vertex->position[k] = be16s(row, 2 * k);
            vertex->normal[k] = s8(row, 12 + k);
        }
        vertex->flags = u8(row, 7);
        vertex->st[0] = be16s(row, 8);
        vertex->st[1] = be16s(row, 10);
    }
    return out;
}

static BytesList stride_rows(Bytes block, size_t stride)
{
    size_t have = be32(block, 0), count = be32(block, 4);
    NEED(have == stride && block.size >= 8 + stride * count, "a table of stride %zu is no table of stride %zu", have, stride);
    return table(cut(block, 0, 8 + stride * count), stride, false, 0);
}

Place *n64_rest(Bytes block, size_t *count)
{
    BytesList found = stride_rows(block, 20);
    Place *out = mem(found.count, sizeof *out);
    for (size_t i = 0; i < found.count; i++) {
        Bytes row = found.items[i];
        Quat turn;
        for (size_t k = 0; k < 4; k++) {
            turn.v[k] = be16s(row, 12 + 2 * k);
        }
        out[i] = (Place){{{be_float(row, 0), be_float(row, 4), be_float(row, 8)}}, quat_unit(turn)};
    }
    *count = found.count;
    return out;
}

static const double *track_at(const N64Tracks *tracks, size_t number, size_t frame)
{
    NEED(number < tracks->count && frame < tracks->frames, "a joint names the track %zu of %zu", number, tracks->count);
    return tracks->values + (number * tracks->frames + frame) * tracks->channels;
}

Poses n64_poses(Bytes pairs, Bytes rest, size_t frames, const N64Tracks *positions, const N64Tracks *rotations)
{
    size_t joints;
    const Place *places = n64_rest(rest, &joints);
    BytesList links = stride_rows(pairs, 4);
    NEED(links.count == joints, "the track table and the rest table differ in joints");
    Poses out = {0};
    for (size_t frame = 0; frame < frames; frame++) {
        Place *pose = mem(joints, sizeof *pose);
        for (size_t i = 0; i < joints; i++) {
            unsigned moving = be16(links.items[i], 0), turning = be16(links.items[i], 2);
            pose[i] = places[i];
            if (moving != 0xFFFF) {
                memcpy(pose[i].at.v, track_at(positions, moving, frame), sizeof pose[i].at.v);
            }
            if (turning != 0xFFFF) {
                Quat turn;
                memcpy(turn.v, track_at(rotations, turning, frame), sizeof turn.v);
                pose[i].turn = quat_unit(turn);
            }
        }
        PUSH(&out, pose);
    }
    return out;
}

void n64_rgba(unsigned word, uint8_t out[static 4])
{
    for (int k = 0; k < 3; k++) {
        unsigned value = word >> (11 - 5 * k) & 31;
        out[k] = (uint8_t)(value << 3 | value >> 2);
    }
    out[3] = word & 1 ? 255 : 0;
}

void n64_tinted(unsigned pair, Tint tint, uint8_t out[static 4])
{
    for (int k = 0; k < 3; k++) {
        int light = tint.light >> (24 - 8 * k) & 255, dark = tint.dark >> (24 - 8 * k) & 255;
        out[k] = (uint8_t)whole(dark + (double)((light - dark) * (int)(pair >> 8)) / 255);
    }
    out[3] = (uint8_t)pair;
}

bool has_holes(const uint8_t *rgba, size_t pixels)
{
    for (size_t i = 0; i < pixels; i++) {
        if (!rgba[4 * i + 3]) {
            return true;
        }
    }
    return false;
}

static Bytes texture_part(const BytesList *parts, size_t index)
{
    NEED(parts->count == 3, "a texture holds %zu parts", parts->count);
    return plain(parts->items[index]);
}

bool n64_is_grey(Bytes member)
{
    if (!member.size) {
        return false; /* a picture that an edition lacks */
    }
    BytesList parts = members(member);
    return u8(texture_part(&parts, 0), 0) == GREY;
}

/* The texel at a place of a frame of 4, 8 or 16 bits. */
static unsigned texel(Bytes data, unsigned bits, size_t at)
{
    if (bits == 16) {
        return be16(data, 2 * at);
    }
    unsigned byte = u8(data, at * bits / 8);
    return bits == 8 ? byte : at % 2 ? byte & 15 : byte >> 4;
}

/* The header of a set of the texture bank with its two other parts. */
typedef struct {
    size_t width, height, size; /* size is the bytes of a frame */
    unsigned bits, ticks;
    BytesList frames, palettes; /* no palettes for a frame of 16 bits */
} TextureSet;

static TextureSet read_set(Bytes member, const Tint *tint)
{
    static const unsigned depths[] = {8, 4, 0, 4, 16};
    BytesList parts = members(member);
    Bytes head = texture_part(&parts, 0);
    unsigned kind = u8(head, 0);
    NEED(kind < COUNT(depths) && depths[kind], "texture format %u is not known", kind);
    NEED((kind == GREY) == (tint != nullptr), "a texture of format %u was read %s tints", kind, tint ? "with" : "without");
    NEED(u8(head, 2) <= 10 && u8(head, 3) <= 10, "a texture is too large");
    TextureSet out = {.width = (size_t)1 << u8(head, 2), .height = (size_t)1 << u8(head, 3), .bits = depths[kind],
                      .ticks = u8(head, 1)};
    out.size = out.width * out.height * out.bits / 8;
    out.frames = members(texture_part(&parts, 1));
    out.palettes = out.bits == 16 ? (BytesList){0} : members(texture_part(&parts, 2));
    NEED(out.frames.count, "a texture has no frame");
    return out;
}

static uint8_t *read_frame(const TextureSet *set, Bytes frame, Bytes palette, const Tint *tint)
{
    size_t pixels = set->width * set->height;
    uint8_t *out = mem(pixels, 4);
    NEED(frame.size >= set->size, "a texture frame is shorter than its size");
    for (size_t i = 0; i < pixels; i++) {
        unsigned word = texel(frame, set->bits, i);
        if (set->bits != 16) {
            NEED(2 * word + 2 <= palette.size, "a texel is past its palette");
            word = be16(palette, 2 * word);
        }
        if (tint) {
            n64_tinted(word, *tint, out + 4 * i);
        } else {
            n64_rgba(word, out + 4 * i);
        }
    }
    return out;
}

Texture n64_texture(Bytes member, const Tint *tint)
{
    TextureSet set = read_set(member, tint);
    Texture out = {set.width, set.height, mem(set.frames.count, sizeof *out.frames), set.frames.count, set.ticks};
    Bytes palette = {0};
    for (size_t i = 0; i < set.palettes.count; i++) {
        palette = set.palettes.items[i].size > palette.size ? set.palettes.items[i] : palette;
    }
    for (size_t i = 0; i < out.count; i++) {
        out.frames[i] = read_frame(&set, set.frames.items[i], palette, tint);
    }
    return out;
}

/* A frame with the palette of its number. The shorter list holds its last one for the rest. */
static Texture paired(const TextureSet *set, const Tint *tint)
{
    size_t frames = set->frames.count, palettes = set->palettes.count, count = frames > palettes ? frames : palettes;
    Texture out = {set->width, set->height, mem(count, sizeof *out.frames), count, set->ticks};
    for (size_t i = 0; i < count; i++) {
        Bytes palette = palettes ? set->palettes.items[i < palettes ? i : palettes - 1] : (Bytes){0};
        out.frames[i] = read_frame(set, set->frames.items[i < frames ? i : frames - 1], palette, tint);
    }
    return out;
}

Texture n64_stored_texture(Bytes member, const Tint *tint)
{
    TextureSet set = read_set(member, tint);
    return paired(&set, tint);
}

Texture n64_paired_texture(Bytes member, const Tint *tint)
{
    TextureSet set = read_set(member, tint);
    size_t frames = set.frames.count, palettes = set.palettes.count;
    NEED(set.bits == 16 || frames == 1 || palettes == 1 || palettes == frames, "a texture has %zu palettes for %zu frames", palettes,
         frames);
    NEED(set.ticks, "a texture names no time for its pictures");
    return paired(&set, tint);
}

int n64_variation(Bytes actor, size_t at)
{
    int out = s8(actor, at);
    NEED(out >= RUNS_THROUGH, "an actor names the picture %d", out);
    return out;
}

static Face slots_of(const int slots[static SLOTS], unsigned word)
{
    Face out = {{slots[word >> 10 & 31], slots[word >> 5 & 31], slots[word & 31]}};
    NEED(out.corner[0] >= 0 && out.corner[1] >= 0 && out.corner[2] >= 0, "a triangle names an empty slot");
    return out;
}

Faces n64_ring_faces(const uint16_t *words, size_t word_count, size_t count)
{
    int slots[SLOTS];
    for (int i = 0; i < SLOTS; i++) {
        slots[i] = i < (int)count ? i : -1;
    }
    size_t loaded = count < SLOTS ? count : SLOTS;
    Faces out = {0};
    for (size_t w = 0; w < word_count; w++) {
        Face face = slots_of(slots, words[w]);
        if (face.corner[0] != face.corner[1] || face.corner[1] != face.corner[2]) {
            PUSH(&out, face);
        }
        if (words[w] & 0x8000) {
            for (size_t end = loaded + REFILL; loaded < end && loaded < count; loaded++) {
                slots[loaded % SLOTS] = (int)loaded;
            }
        }
    }
    NEED(loaded == count, "the words load %zu of %zu vertices", loaded, count);
    return out;
}

void n64_texels(const int st[static 2], uint32_t scale, double out[static 2])
{
    out[0] = st[0] / 32.0 * (scale >> 16) / 65536;
    out[1] = st[1] / 32.0 * (scale & 0xFFFF) / 65536;
}

/* A vertex that takes new texture coordinates. It is numbered after the block. */
typedef struct {
    int source, st[2];
} Copy;

/* The slot ring of the later layout, which lives across the batches of one mesh. */
typedef struct {
    size_t count, cursor;
    int slots[SLOTS];
    int joint;
    int *joints; /* of each vertex */
    struct {
        Copy *items;
        size_t count, room;
    } copies;
} Window;

/* Runs the commands of one batch: a triangle, a vertex load, a joint, or new texture coordinates for a slot. */
static Faces window_faces(Window *window, Bytes body)
{
    Faces out = {0};
    size_t at = 0;
    while (at + 2 <= body.size) {
        unsigned word = be16(body, at), top = word >> 8;
        if (!word) {
            break;
        }
        if (word & 0x8000) {
            PUSH(&out, slots_of(window->slots, word));
            at += 2;
        } else if (top >> 4 == 2) {
            unsigned count = word & 31 ? word & 31 : SLOTS, first = word >> 5 & 127;
            NEED(first + count <= SLOTS && window->cursor + count <= window->count, "a vertex load leaves the ring or the block");
            for (unsigned i = 0; i < count; i++) {
                window->joints[window->cursor] = window->joint;
                window->slots[first + i] = (int)window->cursor++;
            }
            at += 2;
        } else if (top == 0x40) {
            window->joint = word & 255;
            at += 2;
        } else {
            NEED(top >= 0x60 && top <= 0x7F && at + 5 <= body.size && window->slots[top & 31] >= 0,
                 "batch command %#06x is not known", word);
            int old = window->slots[top & 31];
            int source = old < (int)window->count ? old : window->copies.items[old - (int)window->count].source;
            window->slots[top & 31] = (int)(window->count + window->copies.count);
            PUSH(&window->copies, (Copy){source, {be16s(body, at + 1), be16s(body, at + 3)}});
            at += 5;
        }
    }
    NEED(all_zero(cut(body, at, body.size)), "bytes follow the end of a batch");
    return out;
}

static Vec vec_of(const int values[static 3]) { return (Vec){{values[0], values[1], values[2]}}; }

/* Gives the batch the corners that its faces use, in the order of the block. */
static void set_corners(Batch *batch, const Window *window, const N64Vertices *block, Faces faces, uint32_t scale)
{
    Ints used = {0};
    for (size_t i = 0; i < 3 * faces.count; i++) {
        PUSH(&used, faces.items[i / 3].corner[i % 3]);
    }
    ints_unique(&used);
    batch->corner_count = used.count;
    batch->corners = mem(used.count, sizeof *batch->corners);
    for (size_t i = 0; i < used.count; i++) {
        int source = used.items[i];
        double uv[2];
        if (source < (int)window->count) {
            n64_texels(block->items[source].st, scale, uv);
        } else {
            const Copy *copy = &window->copies.items[source - (int)window->count];
            source = copy->source;
            uv[0] = copy->st[0] / 32.0;
            uv[1] = copy->st[1] / 32.0;
        }
        const N64Vertex *vertex = &block->items[source];
        batch->corners[i] = (Corner){.joint = window->joints[source], .position = vec_of(vertex->position),
                                     .normal = vec_of(vertex->normal), .uv = {uv[0], uv[1]}, .flags = vertex->flags,
                                     .stored = {(uint8_t)vertex->normal[0], (uint8_t)vertex->normal[1], (uint8_t)vertex->normal[2]},
                                     .added = {vertex->added[0], vertex->added[1], vertex->added[2]},
                                     .vertex = (size_t)source};
    }
    for (size_t i = 0; i < 3 * faces.count; i++) {
        int *corner = &faces.items[i / 3].corner[i % 3];
        *corner = ints_index(&used, *corner);
    }
    batch->faces = faces;
}

Batches n64_batches(const N64Vertices *block, const BytesList *commands, size_t flag_word, size_t colour_word, const Ints *grey)
{
    Window window = {.count = block->count, .joints = mem(block->count, sizeof *window.joints)};
    memset(window.slots, -1, sizeof window.slots);
    Batches out = {0};
    for (size_t i = 0; i < commands->count; i++) {
        BytesList parts = members(commands->items[i]);
        NEED(parts.count == 2, "a batch holds no header and body");
        Bytes head = plain(parts.items[0]);
        NEED(head.size == 24, "the header of a batch has %zu bytes", head.size);
        Faces faces = window_faces(&window, plain(parts.items[1]));
        if (!faces.count) {
            continue;
        }
        uint32_t flags = be32(head, 4 * flag_word), first = be32(head, 0);
        Batch batch = {.skin = {.texture = picture_number((int)first)}, .colour = {255, 255, 255, 255}, .mirror = flags & FLAG_MIRROR,
                       .double_sided = flags & FLAG_DOUBLE, .blend = flags & FLAG_BLEND};
        if (first == UINT32_MAX) {
            memcpy(batch.colour, head.data + 4 * colour_word, 4);
        } else if (grey && ints_index(grey, (int)first) >= 0) {
            batch.skin.tinted = true;
            batch.skin.tint = (Tint){be32(head, 4 * colour_word), be32(head, 4 * colour_word + 4)};
        }
        set_corners(&batch, &window, block, faces, be32(head, 20));
        PUSH(&out, batch);
    }
    NEED(window.cursor == window.count, "the batches load %zu of %zu vertices", window.cursor, window.count);
    return out;
}

uint32_t bits_take(Bits *bits, unsigned width)
{
    NEED(bits->at + width <= 8 * bits->data.size, "an animation stream ends early");
    uint64_t out = 0;
    for (unsigned done = 0; done < width;) {
        unsigned skip = bits->at % 8, part = 8 - skip < width - done ? 8 - skip : width - done;
        out |= (uint64_t)(bits->data.data[bits->at / 8] >> skip & ((1u << part) - 1)) << done;
        done += part;
        bits->at += part;
    }
    return (uint32_t)out;
}

enum { SYNC = 123454321, MOST_FRAMES = 4096 };

/* Reads one channel of a track. out has the numbers of one channel stride apart. */
static void read_channel(Bits *bits, int encoding, size_t frames, bool rotation, double *out, size_t stride)
{
    NEED(bits_take(bits, 31) == SYNC, "an animation channel has no sync word");
    if (encoding == 2) {
        for (size_t i = 0; i < frames; i++) {
            out[i * stride] = float_of(bits_take(bits, 32));
        }
        return;
    }
    unsigned segments = encoding == 0 ? bits_take(bits, 6) : 0;
    double range[2];
    for (int i = 0; i < 2; i++) {
        range[i] = rotation ? -1 + 2.0 * bits_take(bits, 6) / 63 : float_of(bits_take(bits, 32));
    }
    double low = range[0], high = range[1];
    unsigned width = bits_take(bits, 6);
    NEED(width <= 32, "an animation channel has numbers of %u bits", width);
    double full = ldexp(1, (int)width) - 1;
    if (encoding == 1) {
        for (size_t i = 0; i < frames; i++) {
            out[i * stride] = low + (width ? bits_take(bits, width) / full : 0.5) * (high - low);
        }
        return;
    }
    size_t done = 0;
    for (unsigned s = 0; s < segments; s++) {
        size_t span = bits_take(bits, 6);
        double p[4];
        for (int i = 0; i < 4; i++) {
            p[i] = bits_take(bits, width);
        }
        NEED(done + span <= frames, "the segments of a channel cover more than %zu frames", frames);
        double scale = width ? (high - low) / full : 0, step = span >= 2 ? 1 / (double)(span - 1) : 1;
        double c1 = (32 * p[1] - 21 * p[0] - 12 * p[2] + p[3]) / 3 * scale * step;
        double c2 = (14 * p[0] - 32 * p[1] + 20 * p[2] - 2 * p[3]) * scale * pow(step, 2);
        double c3 = (64 * p[1] - 24 * p[0] - 48 * p[2] + 8 * p[3]) / 3 * scale * pow(step, 3);
        for (size_t i = 0; i < span; i++, done++) {
            double t = (double)i;
            out[done * stride] = width ? p[0] * scale + low + c1 * t + c2 * t * t + c3 * (t * t * t) : (low + high) / 2;
        }
    }
    NEED(done == frames, "the segments of a channel cover %zu of %zu frames", done, frames);
}

static N64Tracks read_tracks(Bytes data, int encoding, size_t frames, size_t count, size_t channels)
{
    uint8_t *turned = mem(data.size / 4, 4);
    for (size_t i = 0; i < data.size / 4 * 4; i++) {
        turned[i] = data.data[i / 4 * 4 + 3 - i % 4];
    }
    Bits bits = {.data = {turned, data.size / 4 * 4}};
    N64Tracks out = {.values = mem(count * frames * channels, sizeof *out.values), .count = count, .frames = frames,
                     .channels = channels};
    for (size_t i = 0; i < count * channels; i++) {
        double *first = out.values + i / channels * frames * channels + i % channels;
        read_channel(&bits, encoding, frames, channels == 4, first, channels);
    }
    return out;
}

size_t n64_cubic_tracks(Bytes streams, N64Tracks *positions, N64Tracks *rotations)
{
    BytesList parts = members(streams);
    NEED(parts.count == 3, "a clip holds no header, positions and rotations");
    Bytes header = plain(parts.items[0]);
    int32_t frames = be32s(header, 4), encoding = be32s(header, 8), turning = be32s(header, 16), moving = be32s(header, 20);
    NEED(frames > 0 && frames <= MOST_FRAMES && encoding >= 0 && encoding <= 2 && turning >= 0 && moving >= 0 &&
             turning <= MOST_FRAMES && moving <= MOST_FRAMES,
         "an animation header is out of range");
    *positions = read_tracks(plain(parts.items[1]), encoding, (size_t)frames, (size_t)moving, 3);
    *rotations = read_tracks(plain(parts.items[2]), encoding, (size_t)frames, (size_t)turning, 4);
    return (size_t)frames;
}
