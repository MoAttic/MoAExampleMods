/* Turok of the first game: object 482 of the model bank.
 *
 * A node of the geometry is a child list, a matrix leaf and its levels. A vertex is local to its node. A clip is seven chunks: the root
 * yaw of each frame, the track numbers of each node, the rest places, the position sets, the rotation sets, the transitions and the
 * events. A set is one delta coded stream. */
#include "core/skin.h"
#include "games/turok1/turok1.h"

enum { OBJECT = 482, JOINTS = 39 };

static const char *const NAMES[JOINTS] = {
    "pelvis",      "thigh_l",   "shin_l",      "foot_l",      "toe_l",       "thigh_r",     "shin_r",      "foot_r",
    "toe_r",       "flap_r_a",  "flap_r_b",    "flap_l_a",    "flap_l_b",    "chest",       "clavicle_l",  "upper_arm_l",
    "forearm_l",   "hand_l",    "clavicle_r",  "upper_arm_r", "forearm_r",   "hand_r",      "neck",        "head",
    "crest",       "crest_l",   "crest_r",     "crest_top",   "crest_end",   "braid_r_a",   "braid_r_b",   "braid_r_c",
    "braid_r_d",   "braid_r_e", "braid_l_a",   "braid_l_b",   "braid_l_c",   "braid_l_d",   "braid_l_e",
};

/* Chosen by eye from drawings of all 16. The object has no clip for the other names. */
static const struct {
    const char *name;
    int number;
} CLIPS[] = {{"portrait", 12}, {"idle_breath", 12}, {"run", 14}, {"jump", 13}, {"pain", 11}, {"death", 1}};

/* One delta stream: a sample count, a 6 bit header for each block of 4 samples, then the steps of each channel. */
static size_t read_stream(Bytes data, size_t channels, int **out)
{
    /* Factors of the delta decoder, as the engine holds them. */
    static const int64_t newer_factor[] = {0, 61440, 124928, 117760}, older_factor[] = {0, 0, -61440, -53248};
    size_t count = be16(data, 0);
    Bits steps = {data, 16 + 6 * ((count + 3) / 4)};
    int *samples = mem(count * channels, sizeof *samples);
    for (size_t c = 0; c < channels; c++) {
        Bits headers = {data, 16};
        int32_t total = (int8_t)bits_take(&steps, 8) * 256, older = 0, newer = 0;
        unsigned code = 0;
        for (size_t i = 0; i < count; i++) {
            if (i % 4 == 0) {
                code = bits_take(&headers, 6);
            }
            int32_t step = (int32_t)bits_take(&steps, 3);
            step -= step >= 4 ? 8 : 0;
            int32_t mixed = (int32_t)(uint32_t)(newer_factor[code >> 4] * newer + older_factor[code >> 4] * older);
            int32_t made = step * (1 << (code & 15)) + (mixed >> 16);
            older = newer;
            newer = made;
            total += newer;
            samples[i * channels + c] = total < -32768 ? -32768 : total > 32767 ? 32767 : total;
        }
    }
    *out = samples;
    return count;
}

/* A flag, an offset and a scale, then a stream of three channels, or raw floats when the flag is 0. */
static void read_positions(Bytes record, size_t frames, double *out)
{
    if (!be32(record, 0)) {
        for (size_t i = 0; i < 3 * frames; i++) {
            out[i] = be_float(record, 20 + 4 * i);
        }
        return;
    }
    int *samples;
    double scale = be_float(record, 16);
    NEED(read_stream(cut(record, 20, record.size), 3, &samples) == frames, "a track does not hold one sample for each frame");
    for (size_t i = 0; i < 3 * frames; i++) {
        out[i] = samples[i] * scale / 32767 + be_float(record, 4 + 4 * (i % 3));
    }
}

static BytesList records(Bytes data)
{
    size_t stride = be32(data, 0), count = be32(data, 4);
    NEED(data.size >= 8 + stride * count, "a track table is shorter than its rows");
    return table(cut(data, 0, 8 + stride * count), stride, false, 0);
}

static Poses read_clip(Bytes packed)
{
    BytesList parts = members(packed);
    NEED(parts.count >= 5, "a clip holds %zu chunks", parts.count);
    Bytes turns = plain(parts.items[0]);
    size_t frames = be32(turns, 4);
    NEED(all_zero(cut(turns, 8, 8 + 2 * frames)), "a clip turns its root, which this reader does not apply");
    BytesList moving = records(plain(parts.items[3])), turning = records(plain(parts.items[4]));
    N64Tracks positions = {mem(3 * frames * moving.count, sizeof(double)), moving.count, frames, 3};
    N64Tracks rotations = {mem(4 * frames * turning.count, sizeof(double)), turning.count, frames, 4};
    for (size_t i = 0; i < moving.count; i++) {
        read_positions(moving.items[i], frames, positions.values + 3 * frames * i);
    }
    for (size_t i = 0; i < turning.count; i++) {
        int *samples;
        NEED(read_stream(turning.items[i], 4, &samples) == frames, "a track does not hold one sample for each frame");
        for (size_t k = 0; k < 4 * frames; k++) {
            rotations.values[4 * frames * i + k] = samples[k];
        }
    }
    return n64_poses(plain(parts.items[1]), plain(parts.items[2]), frames, &positions, &rotations);
}

/* A looping clip without the walk of its roots. The last frame stands one stride ahead of the first, and the game moves the player
 * itself, so each root loses that straight line along the ground. Sway and height stay. */
static void keep_in_place(Poses *frames, const int *parents)
{
    NEED(frames->count >= 2, "a clip of one frame has no stride");
    for (size_t j = 0; j < JOINTS; j++) {
        Vec stride = vec_minus(frames->items[frames->count - 1][j].at, frames->items[0][j].at);
        for (size_t i = 0; parents[j] < 0 && i < frames->count; i++) {
            double part = (double)i / (double)(frames->count - 1);
            frames->items[i][j].at.v[0] -= stride.v[0] * part;
            frames->items[i][j].at.v[1] -= stride.v[1] * part;
        }
    }
}

static Batch read_batch(Bytes raw, int joint)
{
    BytesList parts = members(raw);
    NEED(parts.count == 3, "a batch holds %zu parts", parts.count);
    Bytes head = plain(parts.items[0]), words = plain(parts.items[1]);
    N64Vertices points = n64_vertices(plain(parts.items[2]), true);
    size_t count = be32(words, 4);
    uint16_t *row = mem(count, sizeof *row);
    for (size_t i = 0; i < count; i++) {
        row[i] = (uint16_t)be16(words, 8 + 2 * i);
    }
    Batch out = {.skin = {.texture = (int)be32(head, 0)}, .colour = {255, 255, 255, 255}, .corner_count = points.count,
                 .corners = mem(points.count, sizeof *out.corners), .faces = n64_ring_faces(row, count, points.count)};
    /* The words wind clockwise seen from the side of the normals, and a model file winds the other way. */
    for (size_t i = 0; i < out.faces.count; i++) {
        int *corner = out.faces.items[i].corner, last = corner[2];
        corner[2] = corner[1];
        corner[1] = last;
    }
    if (out.skin.texture == NO_TEXTURE) {
        memcpy(out.colour, cut(head, 8, 12).data, 4);
    }
    for (size_t i = 0; i < points.count; i++) {
        const N64Vertex *p = &points.items[i];
        Corner *corner = &out.corners[i];
        corner->joint = joint;
        for (int k = 0; k < 3; k++) {
            corner->position.v[k] = p->position[k];
            corner->normal.v[k] = p->normal[k];
        }
        n64_texels(p->st, be32(head, 16), corner->uv);
    }
    return out;
}

static Batches read_nodes(const BytesList *nodes, int *parents, Ints *used)
{
    Batches out = {0};
    for (size_t i = 0; i < nodes->count; i++) {
        BytesList parts = members(nodes->items[i]);
        Bytes links = plain(member(&parts, 0));
        for (size_t k = 0; k < be32(links, 4); k++) {
            uint32_t child = be32(links, 8 + 4 * k);
            NEED(child < nodes->count, "a joint names no child %u", child);
            parents[child] = (int)i;
        }
        BytesList details = members(member(&parts, 2));
        BytesList batches = details.count ? members(details.items[0]) : (BytesList){0};
        for (size_t k = 0; k < batches.count; k++) {
            Batch batch = read_batch(batches.items[k], (int)i);
            if (batch.skin.texture != NO_TEXTURE) {
                PUSH(used, batch.skin.texture);
            }
            PUSH(&out, batch);
        }
    }
    ints_unique(used);
    return out;
}

Fighter turok1_character(Pack *pack)
{
    const Source *source = pack->source;
    Spans objects = layout_bank(&TUROK1, source, "objects"), bank = layout_bank(&TUROK1, source, "pictures");
    Span span = span_at(&objects, OBJECT, "object");
    Json *rows = json_list();
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", 0}, {"index", OBJECT}));
    BytesList parts = members(cut(source->data, span.start, span.end));
    BytesList geometry = members(member(&parts, 1)), nodes = members(member(&geometry, 1)), moves = members(member(&parts, 2));
    NEED(nodes.count == JOINTS, "the figure has %zu joints and not %d", nodes.count, JOINTS);
    int parents[JOINTS];
    memset(parents, -1, sizeof parents);
    Ints used = {0};
    Batches batches = read_nodes(&nodes, parents, &used);
    FigureTexture *textures = mem(used.count, sizeof *textures);
    for (size_t i = 0; i < used.count; i++) {
        Span at = span_at(&bank, (size_t)used.items[i], "texture");
        textures[i] = (FigureTexture){used.items[i], n64_texture(cut(source->data, at.start, at.end), nullptr)};
        json_push(rows, SOURCE_SPAN(source, at.start, at.end, {"slot", 3}, {"index", used.items[i]}));
    }
    FigureClip clips[COUNT(CLIPS)];
    for (size_t i = 0; i < COUNT(CLIPS); i++) {
        clips[i] = (FigureClip){CLIPS[i].name, CLIPS[i].number, read_clip(member(&moves, (size_t)CLIPS[i].number))};
        if (!strcmp(clips[i].name, "run")) {
            keep_in_place(&clips[i].frames, parents);
        }
    }
    static const Masses masses = {.pelvis = 12, .chest = 24, .head = 5, .upper_arm = 2.5, .forearm = 1.5, .hand = 0.6, .thigh = 9,
                                  .shin = 4, .foot = 1.2};
    Figure figure = {.id = "turok", .title = "Turok", .metres = 1 / 240.0, .joints = NAMES, .parents = parents,
                     .joint_count = JOINTS, .batches = batches, .textures = textures, .texture_count = used.count, .clips = clips,
                     .clip_count = COUNT(CLIPS), .hand = "hand_r", .head = "head", .chest = "chest", .upper = NAMES + 13,
                     .upper_count = JOINTS - 13, .lower = NAMES + 1, .lower_count = 12, .bodies = human_bodies(&masses),
                     .body_count = BODY_COUNT};
    return figure_write(pack, &figure, rows);
}
