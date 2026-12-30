/* The RenderWare files of the disc: VER2 archives, skinned DFF clumps and PS2 texture dictionaries.
 *
 * The body parts of the player hold plain geometry, and the clump of Big Smoke holds geometry in the form of the console. Every number of a
 * clump stays as stored: metres, z up. */
#include <ctype.h>
#include <math.h>

#include "core/sha256.h"
#include "games/gtasa/gtasa.h"
#include "ps2/ps2.h"

/* The kinds of a chunk. */
enum {
    PLAIN = 0x01, WORDS = 0x02, EXTENSION = 0x03, PICTURE_NAME = 0x06, MATERIAL = 0x07, MATERIALS = 0x08, FRAMES = 0x0E,
    GEOMETRY = 0x0F, CLUMP = 0x10, ATOMIC = 0x14, TEXTURE = 0x15, DICTIONARY = 0x16, GEOMETRIES = 0x1A,
    SKIN = 0x116, HIERARCHY = 0x11E, MESHES = 0x50E, NATIVE_DATA = 0x510, NAME = 0x0253F2FE,
};
enum { PLATFORM = 4, CHUNK_HEAD = 12 };
enum { PRELIT = 0x08, TEXTURED = 0x04, TEXTURED_TWICE = 0x80, NORMALS = 0x10, NATIVE = 0x01000000 }; /* flags of a geometry */

/* A chunk of a kind, by its place among those of the kind. False when there is none. */
static bool find_chunk(Bytes data, uint32_t kind, size_t number, Bytes *out)
{
    for (size_t at = 0; at + CHUNK_HEAD <= data.size;) {
        uint32_t found = le32(data, at), size = le32(data, at + 4);
        if (!found && !size) { /* zeros after the last one are the padding of the archive */
            return false;
        }
        Bytes body = cut(data, at + CHUNK_HEAD, at + CHUNK_HEAD + size);
        if (found == kind && !number--) {
            *out = body;
            return true;
        }
        at += CHUNK_HEAD + size;
    }
    return false;
}

static Bytes chunk(Bytes data, uint32_t kind)
{
    Bytes out;
    NEED(find_chunk(data, kind, 0, &out), "a part of the disc holds no chunk %#x", kind);
    return out;
}

static const char *short_text(Bytes data, size_t at, size_t size)
{
    Bytes field = cut(data, at, at + size);
    return text("%.*s", (int)size, (const char *)field.data);
}

Json *disc_row(const char *file, const char *entry, size_t start, Bytes data)
{
    return JSON_NEW({"file", json_text(file)}, {"entry", json_text(entry)}, {"start", json_text(text("0x%08zx", start))},
                    {"end", json_text(text("0x%08zx", start + data.size))}, {"sha256", json_text(sha256_text(data))});
}

Bytes reader_file(DiscReader *reader, const char *path)
{
    Bytes out = disc_read_file(reader->disc, path);
    json_push(reader->rows, disc_row(path, strrchr(path, '/') + 1, 0, out));
    return out;
}

static bool same_name(const char *a, const char *b)
{
    for (; *a && tolower((unsigned char)*a) == tolower((unsigned char)*b); a++, b++) {
    }
    return !*a && !*b;
}

Bytes reader_entry(DiscReader *reader, const char *path, const char *name)
{
    enum { ROW = 32 };
    Bytes head = disc_read(reader->disc, path, 0, 8);
    NEED(!memcmp(head.data, "VER2", 4), "%s is no VER2 archive", path);
    Bytes table = disc_read(reader->disc, path, 8, 8 + ROW * (size_t)le32(head, 4));
    for (size_t at = table.size; at; at -= ROW) { /* the last entry of a name counts */
        Bytes row = cut(table, at - ROW, at);
        if (same_name(short_text(row, 8, 24), name)) {
            size_t start = (size_t)le32(row, 0) * DISC_SECTOR, size = le16(row, 6) ? le16(row, 6) : le16(row, 4);
            Bytes out = disc_read(reader->disc, path, start, start + size * DISC_SECTOR);
            json_push(reader->rows, disc_row(path, name, start, out));
            return out;
        }
    }
    fail("%s has no entry %s", path, name);
}

/* The frames of a clump: parents and names, and the bones in the order of their hierarchy. */
typedef struct {
    int *parents;
    const char **names;
    size_t count;
    int *order;     /* the id of each bone */
    int *frame_of;  /* the frame of each bone */
    size_t bones;
} Frames;

static Frames read_frames(Bytes data)
{
    Bytes info = chunk(data, PLAIN), plugins, part;
    Frames out = {.count = le32(info, 0)};
    out.parents = mem(out.count, sizeof *out.parents);
    out.names = mem(out.count, sizeof *out.names);
    int *ids = mem(out.count, sizeof *ids);
    for (size_t i = 0; i < out.count; i++) {
        out.parents[i] = (int)le32(info, 4 + 56 * i + 48);
        NEED(out.parents[i] < (int)i, "a frame of the clump comes before its parent");
        NEED(find_chunk(data, EXTENSION, i, &plugins), "the frames do not give a bone hierarchy");
        out.names[i] = find_chunk(plugins, NAME, 0, &part) ? short_text(part, 0, part.size) : "";
        ids[i] = -1;
        if (!find_chunk(plugins, HIERARCHY, 0, &part)) {
            continue;
        }
        ids[i] = (int)le32(part, 4);
        size_t nodes = le32(part, 8);
        if (nodes) { /* the root of the hierarchy also lists every node: id, index, flags */
            out.bones = nodes;
            out.order = mem(nodes, sizeof *out.order);
            for (size_t k = 0; k < nodes; k++) {
                out.order[k] = (int)le32(part, 20 + 12 * k);
            }
        }
    }
    NEED(out.bones, "the frames do not give a bone hierarchy");
    out.frame_of = mem(out.bones, sizeof *out.frame_of);
    for (size_t k = 0; k < out.bones; k++) {
        out.frame_of[k] = -1;
        for (size_t i = 0; i < out.count; i++) {
            out.frame_of[k] = ids[i] == out.order[k] ? (int)i : out.frame_of[k];
        }
        NEED(out.frame_of[k] >= 0, "the bone %d of the hierarchy has no frame", out.order[k]);
    }
    return out;
}

static Vec float_vec(Bytes data, size_t at) { return (Vec){{le_float(data, at), le_float(data, at + 4), le_float(data, at + 8)}}; }

/* A geometry in the plain form. Answers the offset of the bind matrices in its skin. */
static size_t read_plain(SkinnedMesh *out, Bytes info, Bytes skin)
{
    size_t faces = le32(info, 4), vertices = le32(info, 8), at = 16 + 8 * vertices, points = at + 8 * faces + 24;
    size_t picks = 4 + (size_t)u8(skin, 1), weights = picks + 4 * vertices;
    NEED(info.size == 40 + 32 * vertices + 8 * faces, "the geometry does not have the size of its counts");
    for (size_t i = 0; i < vertices; i++) {
        size_t best = 0;
        for (size_t k = 1; k < 4; k++) {
            best = le_float(skin, weights + 16 * i + 4 * k) > le_float(skin, weights + 16 * i + 4 * best) ? k : best;
        }
        PUSH(out, (Corner){.joint = (int)u8(skin, picks + 4 * i + best), .position = float_vec(info, points + 12 * i),
                           .normal = float_vec(info, points + 12 * (vertices + i)),
                           .uv = {le_float(info, 16 + 8 * i), le_float(info, 20 + 8 * i)}});
    }
    for (size_t i = 0; i < faces; i++) {
        size_t row = at + 8 * i;
        PUSH(&out->faces, (Face){{(int)le16(info, row + 2), (int)le16(info, row), (int)le16(info, row + 6)}});
    }
    return weights + 16 * vertices;
}

/* The VIF stream of a DMA chain. Each tag brings two VIF codes of its own, and a reference points back into the chain. */
static Bytes chain_stream(Bytes chain)
{
    enum { NEXT = 1, REFER = 3, STOP = 6 };
    Buffer out = {0};
    for (size_t at = 0; at + 16 <= chain.size;) {
        uint32_t word = le32(chain, at);
        size_t size = 16 * (size_t)(word & 0xFFFF);
        unsigned kind = word >> 28 & 7;
        NEED(kind == NEXT || kind == REFER || kind == STOP, "a DMA tag of the kind %u is not read here", kind);
        size_t start = kind == REFER ? 16 * (size_t)le32(chain, at + 4) : at + 16;
        put_bytes(&out, cut(chain, at + 8, at + 16));
        put_bytes(&out, cut(chain, start, start + size));
        if (kind == STOP) {
            return bytes_of(&out);
        }
        at += kind == REFER ? 16 : 16 + size;
    }
    fail("the DMA chain has no end");
}

/* The bone of a vertex. A weight is a float whose low bits hold the bone number plus one, times four. */
static int heaviest_bone(const int64_t weights[static 4])
{
    uint32_t best = 0;
    for (int k = 0; k < 4; k++) {
        uint32_t word = (uint32_t)weights[k];
        best = !k || float_of(word & 0xFFFFFC00) > float_of(best & 0xFFFFFC00) ? word : best;
    }
    NEED(best & 0x3FF, "a vertex follows no bone");
    return (int)((best & 0x3FF) >> 2) - 1;
}

static bool same_place(const SkinnedMesh *mesh, int a, int b)
{
    return !memcmp(mesh->items[a].position.v, mesh->items[b].position.v, sizeof mesh->items->position.v);
}

/* One batch of the console form, which is one strip. A place is three numbers over 1024, a texture place two over 4096, a normal three over
 * 127. The fourth number of a place is -32768 where no triangle ends. The rows past the weights only fill the last quadword. A rigid
 * batch has no weights, so its caller counts it, and all of it follows bone 0. rigid is that count, or 0 for a skin. */
static void read_strip(SkinnedMesh *out, const VifUnpack parts[static 4], size_t rigid)
{
    int base = (int)out->count;
    size_t count = rigid ? rigid : parts[3].count;
    NEED(count <= parts[0].count && count <= parts[1].count && count <= parts[2].count, "a batch holds more weights than vertices");
    for (size_t i = 0; i < count; i++) {
        const int64_t *place = parts[0].rows[i], *uv = parts[1].rows[i], *normal = parts[2].rows[i];
        Corner corner = {.joint = rigid ? 0 : heaviest_bone(parts[3].rows[i]), .uv = {(double)uv[0] / 4096, (double)uv[1] / 4096}};
        for (int k = 0; k < 3; k++) {
            corner.position.v[k] = (double)place[k] / 1024;
            corner.normal.v[k] = (double)normal[k] / 127;
        }
        PUSH(out, corner);
        int last = base + (int)i;
        if (i < 2 || place[3] == -32768 || same_place(out, last, last - 1) || same_place(out, last, last - 2) ||
            same_place(out, last - 1, last - 2)) {
            continue;
        }
        PUSH(&out->faces, i % 2 ? (Face){{last - 1, last - 2, last}} : (Face){{last - 2, last - 1, last}});
    }
}

static void read_native(SkinnedMesh *out, Bytes native, size_t meshes)
{
    NEED(le32(native, 12) == PLATFORM, "the native geometry is not of this console");
    for (size_t at = 16, m = 0; m < meshes; m++) {
        size_t size = le32(native, at);
        VifUnpacks parts = vif_unpack(chain_stream(cut(native, at + 8, at + 8 + size)));
        at += 8 + size;
        NEED(parts.count % 4 == 0, "a batch does not hold places, texture places, normals and weights");
        for (size_t i = 0; i < parts.count; i++) {
            NEED(parts.items[i].address == i % 4, "a batch does not hold places, texture places, normals and weights");
        }
        for (size_t i = 0; i < parts.count; i += 4) {
            read_strip(out, parts.items + i, 0);
        }
    }
}

static void read_bones(SkinnedMesh *out, const Frames *frames, Bytes skin, size_t at)
{
    NEED(u8(skin, 0) == frames->bones, "the skin has %u bones and the hierarchy %zu", u8(skin, 0), frames->bones);
    out->bone_count = frames->bones;
    out->bones = mem(frames->bones, sizeof *out->bones);
    for (size_t i = 0; i < frames->bones; i++) {
        Bone *bone = &out->bones[i];
        *bone = (Bone){.id = frames->order[i], .parent = -1};
        for (int above = frames->parents[frames->frame_of[i]]; above >= 0 && bone->parent < 0; above = frames->parents[above]) {
            for (size_t k = 0; k < frames->bones; k++) {
                bone->parent = frames->frame_of[k] == above ? (int)k : bone->parent;
            }
        }
        NEED(bone->parent < (int)i, "a bone comes before its parent");
        for (size_t k = 0; k < 16; k++) {
            bone->inverse[k] = le_float(skin, at + 64 * i + 4 * k);
        }
    }
    for (size_t i = 0; i < out->count; i++) {
        NEED(out->items[i].joint >= 0 && (size_t)out->items[i].joint < out->bone_count, "a vertex names no bone");
    }
}

static SkinnedMesh read_clump(Bytes clump, const Frames *frames)
{
    SkinnedMesh out = {0};
    Bytes geometry = chunk(chunk(clump, GEOMETRIES), GEOMETRY), info = chunk(geometry, PLAIN), extension = chunk(geometry, EXTENSION);
    uint32_t flags = le32(info, 0);
    NEED(!(flags & (PRELIT | TEXTURED_TWICE)) && flags & TEXTURED && flags & NORMALS && le32(info, 12) == 1,
         "the geometry flags %#x do not give one texture and normals", flags);
    Bytes skin = chunk(extension, SKIN);
    size_t at;
    if (flags & NATIVE) {
        skin = chunk(skin, PLAIN);
        NEED(le32(skin, 0) == PLATFORM, "the native skin is not of this console");
        skin = cut(skin, 4, skin.size);
        at = 4 + (size_t)u8(skin, 1);
        read_native(&out, chunk(extension, NATIVE_DATA), le32(chunk(extension, MESHES), 4));
    } else {
        at = read_plain(&out, info, skin);
    }
    read_bones(&out, frames, skin, at);
    return out;
}

SkinnedMesh mesh_read(Bytes data, const char *build)
{
    SkinnedMesh out = {0};
    Bytes clump;
    size_t found = 0;
    for (size_t i = 0; find_chunk(data, CLUMP, i, &clump); i++) {
        Frames frames = read_frames(chunk(clump, FRAMES));
        const char *name = "";
        for (size_t k = frames.count; k-- > 0;) {
            name = *frames.names[k] ? frames.names[k] : name;
        }
        if (!build || !strcmp(name, build)) {
            out = read_clump(clump, &frames);
            found++;
        }
    }
    NEED(found == 1, "%zu clumps of the build %s, and one is wanted", found, build ? build : "of any name");
    return out;
}

/* The colour and the texture of a material by its number. */
static PropSurface read_material(Bytes geometry, size_t number)
{
    Bytes body, picture;
    PropSurface out = {0};
    NEED(find_chunk(chunk(geometry, MATERIALS), MATERIAL, number, &body), "the geometry has no material %zu", number);
    memcpy(out.colour, cut(chunk(body, PLAIN), 4, 8).data, sizeof out.colour);
    if (find_chunk(body, PICTURE_NAME, 0, &picture)) {
        Bytes name = chunk(picture, WORDS);
        out.texture = short_text(name, 0, name.size);
    }
    return out;
}

/* The batches of one material of a rigid mesh. Each is a strip of places, texture places and normals, and the place of painted colours
 * stays empty between the last two. A strip goes on in the next batch with its last two corners again. What the last batch holds past
 * the corners of the mesh fills a quadword. */
static void read_batches(SkinnedMesh *out, const VifUnpacks *parts, size_t corners)
{
    enum { BLOCKS = 3, AGAIN = 2 };
    static const unsigned addresses[BLOCKS] = {0, 1, 3};
    NEED(parts->count && parts->count % BLOCKS == 0, "a batch does not hold places, texture places and normals");
    for (size_t i = 0; i < parts->count; i += BLOCKS) {
        VifUnpack blocks[4] = {0};
        for (size_t k = 0; k < BLOCKS; k++) {
            blocks[k] = parts->items[i + k];
            NEED(blocks[k].address == addresses[k], "a batch does not hold places, texture places and normals");
        }
        size_t again = i ? AGAIN : 0, held = blocks[0].count;
        NEED(held > again, "a batch holds no corner of its own");
        size_t fresh = held - again < corners ? held - again : corners;
        read_strip(out, blocks, again + fresh);
        corners -= fresh;
    }
    NEED(!corners, "the batches lack %zu corners of their mesh", corners);
}

/* The console form of a geometry without a skin: one chain for each material. */
static PropSurfaces read_rigid(Bytes geometry)
{
    PropSurfaces out = {0};
    uint32_t flags = le32(chunk(geometry, PLAIN), 0);
    NEED(flags & NATIVE && !(flags & (PRELIT | TEXTURED_TWICE)) && flags & TEXTURED && flags & NORMALS,
         "the geometry flags %#x do not give a rigid mesh of this console", flags);
    Bytes extension = chunk(geometry, EXTENSION), native = chunk(extension, NATIVE_DATA), meshes = chunk(extension, MESHES);
    NEED(le32(native, 12) == PLATFORM, "the native geometry is not of this console");
    for (size_t m = 0, at = 16; m < le32(meshes, 4); m++) {
        PropSurface surface = read_material(geometry, le32(meshes, 16 + 8 * m));
        size_t size = le32(native, at);
        VifUnpacks parts = vif_unpack(chain_stream(cut(native, at + 8, at + 8 + size)));
        at += 8 + size;
        read_batches(&surface.mesh, &parts, le32(meshes, 12 + 8 * m));
        PUSH(&out, surface);
    }
    return out;
}

/* The way of a frame into the space of the vehicle, with its rows right, up, at and position. */
typedef struct {
    Vec rows[4];
} FramePlace;

static Vec frame_turned(const FramePlace *frame, Vec v)
{
    Vec out = {0};
    for (int row = 0; row < 3; row++) {
        out = vec_add(out, vec_scaled(frame->rows[row], v.v[row]));
    }
    return out;
}

static FramePlace read_frame(Bytes info, size_t number, const FramePlace *above)
{
    FramePlace out;
    for (size_t row = 0; row < 4; row++) {
        out.rows[row] = float_vec(info, 4 + 56 * number + 12 * row);
        out.rows[row] = above ? frame_turned(above, out.rows[row]) : out.rows[row];
    }
    out.rows[3] = above ? vec_add(out.rows[3], above->rows[3]) : out.rows[3];
    return out;
}

static bool ends(const char *name, const char *ending)
{
    size_t size = strlen(name), tail = strlen(ending);
    return size >= tail && !strcmp(name + size - tail, ending);
}

/* Puts the mesh of an atomic on its part, turned as the frame of the part is. */
static void place_mesh(PropPart *part, const FramePlace *frame, Bytes geometry)
{
    PropSurfaces surfaces = read_rigid(geometry);
    for (size_t s = 0; s < surfaces.count; s++) {
        SkinnedMesh *mesh = &surfaces.items[s].mesh;
        for (size_t i = 0; i < mesh->count; i++) {
            mesh->items[i].position = frame_turned(frame, mesh->items[i].position);
            mesh->items[i].normal = frame_turned(frame, mesh->items[i].normal);
        }
        PUSH(&part->surfaces, surfaces.items[s]);
    }
}

PropParts prop_read(Bytes data)
{
    Bytes clump = chunk(data, CLUMP), list = chunk(clump, FRAMES), info = chunk(list, PLAIN), body;
    PropParts out = {0};
    size_t count = le32(info, 0);
    FramePlace *places = mem(count, sizeof *places);
    for (size_t i = 0; i < count; i++) {
        int parent = (int)le32(info, 4 + 56 * i + 48);
        NEED(parent < (int)i, "a frame of the clump comes before its parent");
        places[i] = read_frame(info, i, parent < 0 ? nullptr : &places[parent]);
        bool named = find_chunk(list, EXTENSION, i, &body) && find_chunk(body, NAME, 0, &body);
        PUSH(&out, (PropPart){.name = named ? short_text(body, 0, body.size) : text("part_%zu", i), .parent = parent,
                              .at = places[i].rows[3]});
    }
    for (size_t i = 0; find_chunk(clump, ATOMIC, i, &body); i++) {
        Bytes row = chunk(body, PLAIN), geometry;
        size_t frame = le32(row, 0);
        NEED(frame < count && find_chunk(chunk(clump, GEOMETRIES), GEOMETRY, le32(row, 4), &geometry), "an atomic names no geometry");
        if (!ends(out.items[frame].name, "_vlo")) {
            place_mesh(&out.items[frame], &places[frame], geometry);
        }
    }
    return out;
}

/* The largest level of one texture of the console. */
static Picture read_picture(Bytes body, const char *name)
{
    enum { PALETTE = 0x2000, SWIZZLED = 0x20000, SEND_HEAD = 80 }; /* register writes and the image tag stand before each block */
    Bytes parts[4];
    size_t at = 0;
    for (size_t i = 0; i < COUNT(parts); i++) {
        size_t size = le32(body, at + 4);
        parts[i] = cut(body, at + CHUNK_HEAD, at + CHUNK_HEAD + size);
        at += CHUNK_HEAD + size;
    }
    Bytes info = chunk(parts[3], PLAIN), blocks;
    NEED(find_chunk(parts[3], PLAIN, 1, &blocks), "%s holds no pixels", name);
    size_t width = le32(info, 0), height = le32(info, 4), pixels = le32(info, 48), colours = le32(info, 52);
    uint32_t form = le32(info, 12);
    NEED(le32(info, 8) == 8 && form & PALETTE && colours == SEND_HEAD + 1024, "%s is no 8 bit texture with 256 colours", name);
    size_t sent_width = le32(blocks, 32), sent_height = le32(blocks, 36);
    Bytes indices = form & SWIZZLED ? gs_unswizzle(cut(blocks, SEND_HEAD, SEND_HEAD + 4 * sent_width * sent_height), width, height,
                                                   sent_width, sent_height)
                                    : cut(blocks, SEND_HEAD, SEND_HEAD + width * height);
    const uint8_t *palette = gs_palette(cut(blocks, pixels + SEND_HEAD, pixels + colours));
    uint8_t *rgba = mem(width * height, 4);
    for (size_t i = 0; i < width * height; i++) {
        memcpy(rgba + 4 * i, palette + 4 * indices.data[i], 4);
    }
    return (Picture){width, height, rgba};
}

/* The name of a texture of a dictionary. */
static const char *texture_name(Bytes body)
{
    size_t first = CHUNK_HEAD + le32(body, 4);
    const char *own = short_text(body, first + CHUNK_HEAD, le32(body, first + 4));
    NEED(!memcmp(cut(body, CHUNK_HEAD, CHUNK_HEAD + 4).data, "PS2", 4), "the texture %s is not of this console", own);
    return own;
}

bool texture_find(Bytes data, const char *name, Picture *out)
{
    Bytes dictionary = chunk(data, DICTIONARY), body;
    for (size_t i = 0; find_chunk(dictionary, TEXTURE, i, &body); i++) {
        if (same_name(texture_name(body), name)) {
            *out = read_picture(body, name);
            return true;
        }
    }
    return false;
}

Picture texture_read(Bytes data, const char *name)
{
    Bytes dictionary = chunk(data, DICTIONARY), body;
    Picture out = {0};
    size_t found = 0;
    for (size_t i = 0; find_chunk(dictionary, TEXTURE, i, &body); i++) {
        const char *own = texture_name(body);
        if (!ends(own, "_fat") && !ends(own, "_ripped")) {
            out = read_picture(body, own);
            found++;
        }
    }
    NEED(found == 1, "%s holds %zu textures of the normal build", name, found);
    return out;
}
