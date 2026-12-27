/* Danielle of the third game: variant 0 of object 7 of the model bank.
 *
 * The geometry holds two sets for each variant: the mesh, then its batches. A mesh is a vertex block in plain rows and, as its fifth part, one
 * node row of 112 bytes for each node, with the parent in byte 100. */
#include "core/later.h"
#include "games/turok3/turok3.h"

enum { OBJECT = 7, JOINTS = 17 };

static const char *const NAMES[JOINTS] = {
    "pelvis",    "thigh_r", "shin_r",     "foot_r",      "thigh_l",   "shin_l", "foot_l", "chest", "clavicle_r", "upper_arm_r",
    "forearm_r", "hand_r",  "clavicle_l", "upper_arm_l", "forearm_l", "hand_l", "head",
};

/* Chosen by eye and by the path of the planted foot. None of the 19 was recognised as one of the other names. */
static const ClipRow CLIPS[] = {{"portrait", 0}, {"idle_breath", 0}, {"run", 2}, {"strafe_left", 6}, {"strafe_right", 5},
                                {"jump", 3},     {"pain", 10},       {"death", 11}};

Fighter turok3_character(Pack *pack)
{
    const Source *source = pack->source;
    Spans objects = layout_bank(&TUROK3, source, "objects"), bank = layout_bank(&TUROK3, source, "pictures");
    Span span = span_at(&objects, OBJECT, "object");
    Json *rows = json_list();
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", 0}, {"index", OBJECT}));
    BytesList parts = members(cut(source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    BytesList mesh = members(member(&geometry, 0)), commands = members(member(&geometry, 1));
    N64Vertices block = n64_vertices(plain(member(&mesh, 0)), TUROK3.planes);
    Bytes nodes = plain(member(&mesh, 4));
    size_t stride = be32(nodes, 0);
    NEED(be32(nodes, 4) == JOINTS, "the figure has %u joints and not %d", be32(nodes, 4), JOINTS);
    int parents[JOINTS];
    for (size_t i = 0; i < JOINTS; i++) {
        unsigned parent = u8(nodes, 8 + i * stride + 100);
        parents[i] = parent == 0xFF ? -1 : (int)parent;
    }
    static const Masses masses = {.pelvis = 10, .chest = 18, .head = 4.5, .upper_arm = 1.8, .forearm = 1.2, .hand = 0.5,
                                  .thigh = 7.5, .shin = 3.5, .foot = 1};
    Figure figure = {.id = "danielle", .title = "Danielle", .metres = 1 / 64.0, .joints = NAMES, .parents = parents,
                     .joint_count = JOINTS, .batches = n64_batches(&block, &commands, TUROK3.flag_word, TUROK3.colour_word, nullptr),
                     .clips = later_clips(member(&parts, 2), CLIPS, COUNT(CLIPS)), .clip_count = COUNT(CLIPS), .hand = "hand_r",
                     .head = "head", .chest = "chest", .upper = NAMES + 7, .upper_count = JOINTS - 7, .lower = NAMES + 1,
                     .lower_count = 6, .stray = "hand_r", .twin = "hand_l",
                     .shoulder = "l", /* the right ring covers its own shoulder and stays on the arm */
                     .bodies = human_bodies(&masses), .body_count = BODY_COUNT};
    figure.textures = later_textures(source, &bank, &figure.batches, &figure.texture_count, rows);
    return figure_write(pack, &figure, rows);
}
