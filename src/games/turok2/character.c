/* Turok of the second game: variant 0 of object 83 of the model bank.
 *
 * The geometry holds a vertex block for each variant in byte planes, a set of batches for each variant and one node row of 112 bytes for
 * each node, with the parent in byte 100. A vertex is local to the node that a batch command selects. */
#include "core/later.h"
#include "games/turok2/turok2.h"

enum { OBJECT = 83, JOINTS = 24 };

static const char *const NAMES[JOINTS] = {
    "root",       "pelvis",      "thigh_r",   "shin_r", "foot_r",     "toe_r",       "thigh_l",   "shin_l",
    "foot_l",     "toe_l",       "spine",     "chest",  "neck",       "head",        "head_end",  "clavicle_r",
    "upper_arm_r", "forearm_r",  "hand_r",    "clavicle_l", "upper_arm_l", "forearm_l", "hand_l", "hand_l_end",
};

/* Chosen by eye and by the path of the planted foot. None of the 29 was recognised as one of the other names. */
static const ClipRow CLIPS[] = {{"portrait", 0}, {"idle_breath", 0}, {"run", 2}, {"strafe_left", 6}, {"strafe_right", 7},
                                {"jump", 4},     {"pain", 17},       {"death", 18}};

Fighter turok2_character(Pack *pack)
{
    const Source *source = pack->source;
    Spans objects = layout_bank(&TUROK2, source, "objects"), bank = layout_bank(&TUROK2, source, "pictures");
    Span span = span_at(&objects, OBJECT, "object");
    Json *rows = json_list();
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", 0}, {"index", OBJECT}));
    BytesList parts = members(cut(source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    BytesList blocks = members(member(&geometry, 0)), variants = members(member(&geometry, 2));
    BytesList commands = members(member(&variants, 0)), nodes = members(member(&geometry, 3));
    N64Vertices block = n64_vertices(plain(member(&blocks, 0)), true);
    NEED(nodes.count == JOINTS, "the figure has %zu joints and not %d", nodes.count, JOINTS);
    int parents[JOINTS];
    for (size_t i = 0; i < JOINTS; i++) {
        BytesList node = members(nodes.items[i]);
        unsigned parent = u8(plain(member(&node, 1)), 100);
        parents[i] = parent == 0xFF ? -1 : (int)parent;
    }
    static const Masses masses = {.pelvis = 12, .chest = 24, .head = 5, .upper_arm = 2.5, .forearm = 1.5, .hand = 0.6, .thigh = 9,
                                  .shin = 4, .foot = 1.2};
    Figure figure = {.id = "turok", .title = "Turok", .metres = 1 / 128.0, .joints = NAMES, .parents = parents,
                     .joint_count = JOINTS, .batches = n64_batches(&block, &commands, TUROK2.flag_word, TUROK2.colour_word, nullptr),
                     .clips = later_clips(member(&parts, 2), CLIPS, COUNT(CLIPS)), .clip_count = COUNT(CLIPS), .hand = "hand_r",
                     .head = "head", .chest = "chest", .upper = NAMES + 10, .upper_count = JOINTS - 10, .lower = NAMES + 2,
                     .lower_count = 8, .stray = "hand_r", .twin = "hand_l", .bodies = human_bodies(&masses),
                     .body_count = BODY_COUNT};
    figure.textures = later_textures(source, &bank, &figure.batches, &figure.texture_count, rows);
    return figure_write(pack, &figure, rows);
}
