/* The fighters of the first game: Turok, then the two bosses and the soldier, each an object of the model bank.
 *
 * A node of the geometry is a child list, a matrix leaf and its levels. A vertex is local to its node. A clip is seven chunks: the root
 * yaw of each frame, the track numbers of each node, the rest places, the position sets, the rotation sets, the transitions and the
 * events. A set is one delta coded stream.
 *
 * The rest places of a clip are the bones of the body that it was made on. The clips of the soldier come from three bodies, and the bones
 * of one are half as long as his in the left upper arm. The clips of Turok come from two. A fighter keeps the bones of his idle clip.
 *
 * A figure holds its own weapon in the meshes of its hands and arms. The pack leaves those batches out, so the weapon of the match
 * stands alone in the hand. */
#include "core/limbs.h"
#include "core/skin.h"
#include "core/stance.h"
#include "games/games.h"
#include "games/turok1/turok1.h"

/* The clips of a fighter, in the order of the numbers of a role. No object has a clip for the other names, and Turok alone swims. */
static const char *const CLIP_ROWS[] = {"portrait", "idle_breath", "run", "jump", "pain", "death", "swim_forward"};
enum { IDLE = 1, NONE = -1 };

static const char *const TUROK_JOINTS[] = {
    "pelvis",      "thigh_l",   "shin_l",      "foot_l",      "toe_l",       "thigh_r",     "shin_r",      "foot_r",
    "toe_r",       "flap_r_a",  "flap_r_b",    "flap_l_a",    "flap_l_b",    "chest",       "clavicle_l",  "upper_arm_l",
    "forearm_l",   "hand_l",    "clavicle_r",  "upper_arm_r", "forearm_r",   "hand_r",      "neck",        "head",
    "crest",       "crest_l",   "crest_r",     "crest_top",   "crest_end",   "braid_r_a",   "braid_r_b",   "braid_r_c",
    "braid_r_d",   "braid_r_e", "braid_l_a",   "braid_l_b",   "braid_l_c",   "braid_l_d",   "braid_l_e",
};

static const char *const CAMPAIGNER_JOINTS[] = {
    "pelvis",     "thigh_l",     "shin_l",    "foot_l",  "toe_l",      "thigh_r",     "shin_r",    "foot_r",
    "toe_r",      "flap_a",      "flap_b",    "chest",   "clavicle_l", "upper_arm_l", "forearm_l", "hand_l",
    "clavicle_r", "upper_arm_r", "forearm_r", "hand_r",  "neck",       "head",        "pad_l",     "pad_r",
};

static const char *const LONGHUNTER_JOINTS[] = {
    "pelvis",     "thigh_l",     "shin_l",    "foot_l",  "toe_l",      "holster",     "thigh_r",   "shin_r",
    "foot_r",     "toe_r",       "chest",     "clavicle_l", "upper_arm_l", "forearm_l", "hand_l",  "clavicle_r",
    "upper_arm_r", "forearm_r",  "hand_r",    "neck",    "head",       "hair_a",      "hair_b",    "hair_c",
};

static const char *const SOLDIER_JOINTS[] = {
    "pelvis",  "thigh_l",    "shin_l",      "foot_l",    "toe_l",      "thigh_r",     "shin_r",    "foot_r",
    "toe_r",   "chest",      "clavicle_l",  "upper_arm_l", "forearm_l", "hand_l",     "clavicle_r", "upper_arm_r",
    "forearm_r", "hand_r",   "neck",        "head",
};

/* The batches of one node that a fighter does not wear. batches is the count that the node holds. */
typedef struct {
    int joint;
    size_t batches;
    unsigned dropped; /* a bit for each batch */
} Cut;

struct Role {
    const char *id, *title;
    int object;
    double metres; /* for one unit of the source */
    const char *const *joints;
    size_t joint_count;
    size_t chest;               /* the joints before it are the legs, it and the ones after it the upper body */
    int clips[COUNT(CLIP_ROWS)]; /* chosen by eye from drawings, NONE for one that the object lacks */
    bool jump_travels;          /* the jump clip walks, so it loses its stride as the run does */
    Cut cuts[2];
    size_t cut_count;
    Preview preview; /* its bay of character select */
    Framing face;    /* its portrait */
    const char *second; /* the title of the look with the second pictures of its textures, or NULL */
};

static const Role ROLES[] = {
    {.id = "turok", .preview = {.yaw = 16, .zoom = 1},
     .face = {.zoom = 0.92, .yaw = 28, .frame = 20},
     .title = "Turok", .object = 482, .metres = 1 / 240.0, .joints = TUROK_JOINTS,
     .joint_count = COUNT(TUROK_JOINTS), .chest = 13, .clips = {12, 12, 14, 13, 11, 1, 2}},
    /* The staff in the right hand and the shield on the left forearm. */
    {.id = "campaigner", .preview = {.yaw = -10, .zoom = 1},
     .face = {.zoom = 0.8, .yaw = 14, .pitch = 4, .roll = -4, .clip = 28, .frame = 14},
     .second = "Battle Damaged",
     .title = "Campaigner", .object = 466, .metres = 1 / 92.0, .joints = CAMPAIGNER_JOINTS,
     .joint_count = COUNT(CAMPAIGNER_JOINTS), .chest = 11, .clips = {0, 0, 2, 13, 23, 27, NONE}, .jump_travels = true,
     .cuts = {{14, 6, 0x38}, {19, 4, 0x0C}}, .cut_count = 2},
    /* The rifle, which shares the node of the right hand. */
    {.id = "longhunter", .preview = {.yaw = 20, .zoom = 1},
     .face = {.zoom = 1.08, .yaw = 34, .clip = 17, .frame = 2},
     .title = "Longhunter", .object = 479, .metres = 1 / 95.0, .joints = LONGHUNTER_JOINTS,
     .joint_count = COUNT(LONGHUNTER_JOINTS), .chest = 10, .clips = {0, 0, 2, 15, 18, 20, NONE}, .jump_travels = true,
     .cuts = {{18, 8, 0xFD}}, .cut_count = 1},
    /* The jump is the flight of the run: no clip of the soldier that keeps its heading leaves the ground. */
    {.id = "soldier", .preview = {.yaw = -16, .zoom = 1},
     .face = {.zoom = 0.85, .up = 0.03, .yaw = -20, .clip = 15, .frame = 6},
     .title = "Soldier", .object = 476, .metres = 1 / 76.0, .joints = SOLDIER_JOINTS,
     .joint_count = COUNT(SOLDIER_JOINTS), .chest = 9, .clips = {0, 0, 2, 2, 15, 46, NONE}, .jump_travels = true},
};
static_assert(COUNT(ROLES) == TUROK1_FIGHTERS);

const char *turok1_fighter_at(size_t index) { return index < COUNT(ROLES) ? ROLES[index].id : nullptr; }
const char *turok1_character(size_t index) { return index < COUNT(ROLES) ? ROLES[index].title : nullptr; }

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

/* The track numbers of the first nodes. */
static Bytes first_tracks(Bytes pairs, size_t nodes)
{
    enum { STRIDE = 4 };
    NEED(be32(pairs, 0) == STRIDE && be32(pairs, 4) >= nodes && pairs.size >= 8 + STRIDE * nodes, "a clip has fewer tracks than places");
    Buffer out = {0};
    put_be32(&out, STRIDE);
    put_be32(&out, (uint32_t)nodes);
    put_bytes(&out, cut(pairs, 8, 8 + STRIDE * nodes));
    return bytes_of(&out);
}

FigureMove turok1_move(Bytes packed)
{
    BytesList parts = members(packed);
    NEED(parts.count >= 5, "a clip holds %zu chunks", parts.count);
    Bytes turns = plain(parts.items[0]);
    size_t frames = be32(turns, 4);
    int *turned = mem(frames, sizeof *turned);
    for (size_t i = 0; i < frames; i++) {
        turned[i] = be16s(turns, 8 + 2 * i);
    }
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
    Bytes rest = plain(parts.items[2]);
    FigureMove out = {.turns = turned};
    out.rest = n64_rest(rest, &out.joints);
    out.frames = n64_poses(first_tracks(plain(parts.items[1]), be32(rest, 4)), rest, frames, &positions, &rotations);
    return out;
}

Poses turok1_clip(Bytes packed)
{
    FigureMove out = turok1_move(packed);
    for (size_t i = 0; i < out.frames.count; i++) {
        NEED(!out.turns[i], "a clip turns its root, which this reader does not apply");
    }
    return out.frames;
}

/* A clip without the walk of its roots. The last frame stands one stride ahead of the first, and the game moves the player itself,
 * so each root loses that straight line along the ground. Sway and height stay. */
static void keep_in_place(Poses *frames, const int *parents, size_t joints)
{
    NEED(frames->count >= 2, "a clip of one frame has no stride");
    for (size_t j = 0; j < joints; j++) {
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
    Batch out = {.skin = {.texture = picture_number((int)be32(head, 0)), .tint = {be32(head, 8), be32(head, 12)}},
                 .blend = be32(head, 4) & FLAG_BLEND, .colour = {255, 255, 255, 255}, .corner_count = points.count,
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

Batches turok1_nodes(const Role *role, const BytesList *nodes, int *parents, Ints *used)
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
        unsigned dropped = 0;
        for (size_t c = 0; role && c < role->cut_count; c++) {
            if (role->cuts[c].joint == (int)i) {
                NEED(batches.count == role->cuts[c].batches, "%s: joint %zu holds %zu batches and not %zu", role->id, i,
                     batches.count, role->cuts[c].batches);
                dropped = role->cuts[c].dropped;
            }
        }
        for (size_t k = 0; k < batches.count; k++) {
            if (k < 32 && (dropped >> k & 1)) {
                continue;
            }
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

/* The middle of a clip: the mean place and turn of each joint. The axes of a limb of these figures are rolled about it, so no pose
 * without turns stands. A run swings both sides alike, so its middle stands upright, with limbs that are still bent. */
static Place *middle_of(const Poses *frames, size_t joints)
{
    Place *out = mem(joints, sizeof *out);
    for (size_t j = 0; j < joints; j++) {
        Quat turn = {0};
        Vec at = {0};
        for (size_t f = 0; f < frames->count; f++) {
            const Place *place = &frames->items[f][j], *first = &frames->items[0][j];
            double cosine = 0;
            for (int k = 0; k < 4; k++) {
                cosine += place->turn.v[k] * first->turn.v[k];
            }
            for (int k = 0; k < 4; k++) {
                turn.v[k] += cosine < 0 ? -place->turn.v[k] : place->turn.v[k];
            }
            at = vec_add(at, vec_scaled(place->at, 1 / (double)frames->count));
        }
        out[j] = (Place){at, quat_unit(turn)};
    }
    return out;
}

/* The role with its cuts in the numbers that an image gives the batches of a joint. */
static Role role_here(const Source *source, const Role *role)
{
    Role out = *role;
    for (size_t i = 0; i < out.cut_count; i++) {
        unsigned dropped = 0;
        for (size_t k = 0; k < out.cuts[i].batches; k++) {
            if (role->cuts[i].dropped >> k & 1) {
                dropped |= 1u << source_member(source, text("%s joint %d", role->id, role->cuts[i].joint), (int)k);
            }
        }
        out.cuts[i].dropped = dropped;
    }
    return out;
}

static Fighter read_fighter(Pack *pack, const Role *reference)
{
    const Role here = role_here(pack->source, reference), *role = &here;
    const Source *source = pack->source;
    Spans objects = layout_bank(&TUROK1, source, "objects"), bank = layout_bank(&TUROK1, source, "pictures");
    Span span = span_at(&objects, source_member(source, "objects", role->object), "object");
    Json *rows = json_list();
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", 0}, {"index", role->object}));
    BytesList parts = members(cut(source->data, span.start, span.end));
    BytesList geometry = members(member(&parts, 1)), nodes = members(member(&geometry, 1)), moves = members(member(&parts, 2));
    NEED(nodes.count == role->joint_count, "%s has %zu joints and not %zu", role->id, nodes.count, role->joint_count);
    int *parents = mem(nodes.count, sizeof *parents);
    memset(parents, -1, nodes.count * sizeof *parents);
    Ints used = {0};
    Batches batches = turok1_nodes(role, &nodes, parents, &used);
    FigureTexture *textures = mem(used.count, sizeof *textures);
    Texture *second = mem(used.count, sizeof *second);
    for (size_t i = 0; i < used.count; i++) {
        Span at = span_at(&bank, (size_t)used.items[i], "texture");
        textures[i] = (FigureTexture){used.items[i], n64_paired_texture(cut(source->data, at.start, at.end), nullptr)};
        /* A texture of an enemy holds one picture for each outfit of its actors, each with its own palette. A fighter wears the
         * first. */
        second[i] = textures[i].picture;
        second[i].frames += second[i].count > 1;
        second[i].count = 1;
        textures[i].picture.count = 1;
        json_push(rows, SOURCE_SPAN(source, at.start, at.end, {"slot", 3}, {"index", used.items[i]}));
    }
    FigureClip clips[COUNT(CLIP_ROWS)];
    size_t clip_count = 0;
    const Place *stance = nullptr;
    Poses idle = turok1_clip(member(&moves, source_member(source, role->id, role->clips[IDLE])));
    for (size_t i = 0; i < COUNT(CLIP_ROWS); i++) {
        if (role->clips[i] == NONE) {
            continue;
        }
        FigureClip *clip = &clips[clip_count++];
        *clip = (FigureClip){CLIP_ROWS[i], role->clips[i], turok1_clip(member(&moves, source_member(source, role->id, role->clips[i])))};
        limbs_keep_bones(clip->name, &clip->frames, idle.items[0], parents, role->joint_count);
        if (!strcmp(clip->name, "run") || (role->jump_travels && !strcmp(clip->name, "jump"))) {
            keep_in_place(&clip->frames, parents, role->joint_count);
        }
        if (!strcmp(clip->name, "swim_forward")) {
            limbs_stand_in_place(&clip->frames, idle.items[0], 0, true);
        }
        if (!strcmp(clip->name, "run")) {
            /* the source has z up and its figures face -y */
            stance = stance_of_limbs(role->joints, parents, role->joint_count, middle_of(&clip->frames, role->joint_count),
                                     (Vec){{0, 0, -1}}, (Vec){{0, -1, 0}});
        }
    }
    static const Masses masses = {.pelvis = 12, .chest = 24, .head = 5, .upper_arm = 2.5, .forearm = 1.5, .hand = 0.6, .thigh = 9,
                                  .shin = 4, .foot = 1.2};
    Figure figure = {.id = role->id, .title = role->title, .metres = role->metres, .joints = role->joints, .parents = parents,
                     .joint_count = role->joint_count, .batches = batches, .textures = textures, .texture_count = used.count,
                     .clips = clips, .clip_count = clip_count, .hand = "hand_r", .head = "head", .chest = "chest",
                     .upper = role->joints + role->chest, .upper_count = role->joint_count - role->chest,
                     .bodies = human_bodies(&masses), .body_count = BODY_COUNT,
                     .stance = stance, .cuts = CUTS_FLESH, .face = &role->face};
    limbs_check_arms(&figure);
    Poses shown = turok1_clip(member(&moves, source_member(source, role->id, (int)role->face.clip)));
    limbs_keep_bones("the portrait", &shown, idle.items[0], parents, role->joint_count);
    figure.still = still_of(role->id, &role->face, &shown, role->joint_count);
    Costume damaged;
    if (role->second) {
        damaged = costume_of(&figure, "damaged", role->second, second, 1);
        figure.costumes = &damaged;
        figure.costume_count = 1;
    }
    Fighter out = figure_write(pack, &figure, rows);
    out.preview = &role->preview;
    return out;
}

void turok1_fighters(Pack *pack, Fighter out[static TUROK1_FIGHTERS])
{
    for (size_t i = 0; i < TUROK1_FIGHTERS; i++) {
        out[i] = read_fighter(pack, &ROLES[i]);
    }
}
