/* The 17 fighters of a match of the third game: the bodies 0 to 16 of object 7 of the model bank.
 *
 * The cartridge lists its fighters in a table of its program. A row names the fighter and its actor, and the record of the actor names the
 * body, once for each of four teams. All bodies hang on one skeleton and share one set of clips. The bodies 17 to 30 are the weapons that
 * a fighter holds.
 *
 * The geometry holds two sets for each body: the mesh, then its batches. A mesh is a vertex block in plain rows and, as its fifth part, one
 * node row of 112 bytes for each node, with the parent in byte 100. */
#include "core/later.h"
#include "games/turok3/turok3.h"

enum {
    OBJECT = 7,
    JOINTS = 17,
    TABLE = 0x100150,         /* of the rows, in the image */
    ROW = 28,                 /* bytes: the number of the row from 1, two masks, the name, the talent, the actor and a text */
    ROW_NAME = 12,
    ROW_ACTOR = 20,
    PROGRAM = 0x80000400 - 0x1000, /* what a pointer of the program adds to the place in the image */
    BODY = 0x12,              /* the byte of an actor that names its body for the first team */
    TEAMS = 4,
};

static const char *const NAMES[JOINTS] = {
    "pelvis",    "thigh_r", "shin_r",     "foot_r",      "thigh_l",   "shin_l", "foot_l", "chest", "clavicle_r", "upper_arm_r",
    "forearm_r", "hand_r",  "clavicle_l", "upper_arm_l", "forearm_l", "hand_l", "head",
};

/* Chosen by eye and by the path of the planted foot. None of the 19 was recognised as one of the other names. */
static const ClipRow CLIPS[] = {{"portrait", 0}, {"idle_breath", 0}, {"run", 2}, {"strafe_left", 6}, {"strafe_right", 5},
                                {"jump", 3},     {"pain", 10},       {"death", 11}};

/* A light and a heavy build. */
static const Masses LIGHT = {.pelvis = 10, .chest = 18, .head = 4.5, .upper_arm = 1.8, .forearm = 1.2, .hand = 0.5,
                             .thigh = 7.5, .shin = 3.5, .foot = 1};
static const Masses HEAVY = {.pelvis = 12, .chest = 24, .head = 5, .upper_arm = 2.5, .forearm = 1.5, .hand = 0.6,
                             .thigh = 9, .shin = 4, .foot = 1.2};

const FighterRow TUROK3_FIGHTERS[FIGHTER_COUNT] = {
    {"danielle", "Danielle", &LIGHT, nullptr},       {"joseph", "Joseph", &LIGHT, nullptr},
    {"joshua", "Joshua", &HEAVY, nullptr},           {"adon", "Adon", &LIGHT, nullptr},
    {"spawn", "Spawn", &HEAVY, nullptr},             {"spawn_grunt", "Spawn Grunt", &HEAVY, nullptr},
    {"guard", "Guard", &HEAVY, nullptr},             {"warrior", "Warrior", &HEAVY, nullptr},
    {"ancient", "Ancient", &HEAVY, nullptr},         {"scientist", "Scientist", &HEAVY, nullptr},
    {"legionnaire", "Legionnaire", &HEAVY, nullptr}, {"magmite", "Magmite", &HEAVY, nullptr},
    {"lost_one", "Lost One", &HEAVY, nullptr},       {"infestoid", "Infestoid", &HEAVY, nullptr},
    {"slave", "Slave", &HEAVY, nullptr},             {"swat", "SWAT", &HEAVY, nullptr},
    {"raptor", "Raptor", &HEAVY, nullptr},
};

int turok3_fighter_actor(Bytes image, size_t row)
{
    NEED(row < FIGHTER_COUNT, "there is no fighter %zu", row);
    const char *title = TUROK3_FIGHTERS[row].title;
    size_t at = TABLE + row * ROW, name = (size_t)be32(image, at + ROW_NAME) - PROGRAM, size = strlen(title) + 1;
    Bytes listed = cut(image, name, name + size), known = {(const uint8_t *)title, size};
    NEED(be32(image, at) == row + 1 && same_bytes(listed, known), "row %zu of the fighters is not %s", row, title);
    return (int)be32(image, at + ROW_ACTOR);
}

int turok3_fighter_body(const Actors *actors, int number)
{
    Bytes record = member(&actors->records, (size_t)number);
    unsigned body = u8(record, BODY);
    NEED(be32(record, 0) == ACTOR_PLAYER, "actor %d is no fighter", number);
    for (size_t team = 1; team < TEAMS; team++) {
        NEED(u8(record, BODY + team) == body, "actor %d has another body for team %zu", number, team);
    }
    NEED(body < FIGHTER_COUNT, "actor %d names the body %u, which is a weapon", number, body);
    return (int)body;
}

/* What all fighters share. */
typedef struct {
    const Source *source;
    Spans pictures;
    BytesList geometry;
    Bytes moves;
    Json *rows; /* the byte ranges */
} Cast;

static Cast cast_read(const Source *source, const Actors *actors)
{
    Spans objects = layout_bank(&TUROK3, source, "objects");
    Span span = span_at(&objects, OBJECT, "object");
    BytesList parts = members(cut(source->data, span.start, span.end));
    Cast out = {.source = source, .pictures = layout_bank(&TUROK3, source, "pictures"), .geometry = members(member(&parts, 1)),
                .moves = member(&parts, 2), .rows = json_list()};
    json_push(out.rows, SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK3, "objects")},
                                    {"index", OBJECT}));
    json_push(out.rows, source_span_of(source, TABLE, TABLE + FIGHTER_COUNT * ROW, nullptr, 0));
    json_push(out.rows, actors->source);
    return out;
}

static Fighter write_fighter(Pack *pack, const Cast *cast, const FighterRow *row, size_t body)
{
    BytesList mesh = members(member(&cast->geometry, 2 * body)), commands = members(member(&cast->geometry, 2 * body + 1));
    N64Vertices block = n64_vertices(plain(member(&mesh, 0)), TUROK3.planes);
    Bytes nodes = plain(member(&mesh, 4));
    size_t stride = be32(nodes, 0);
    NEED(be32(nodes, 4) == JOINTS, "%s has %u joints and not %d", row->id, be32(nodes, 4), JOINTS);
    int parents[JOINTS];
    for (size_t i = 0; i < JOINTS; i++) {
        unsigned parent = u8(nodes, 8 + i * stride + 100);
        parents[i] = parent == 0xFF ? -1 : (int)parent;
    }
    Json *rows = json_copy(cast->rows);
    Figure figure = {.id = row->id, .title = row->title, .metres = 1 / 64.0, .joints = NAMES, .parents = parents,
                     .joint_count = JOINTS, .batches = n64_batches(&block, &commands, TUROK3.flag_word, TUROK3.colour_word, nullptr),
                     .clips = later_clips(cast->moves, CLIPS, COUNT(CLIPS)), .clip_count = COUNT(CLIPS), .hand = "hand_r",
                     .head = "head", .chest = "chest", .upper = NAMES + 7, .upper_count = JOINTS - 7, .lower = NAMES + 1,
                     .lower_count = 6, .stray = "hand_r", .twin = "hand_l",
                     .shoulder = "l", /* the right ring covers its own shoulder and stays on the arm */
                     .bodies = human_bodies(row->masses), .body_count = BODY_COUNT};
    figure.textures = later_textures(cast->source, &cast->pictures, &figure.batches, &figure.texture_count, rows);
    Fighter out = figure_write(pack, &figure, rows);
    out.preview = row->preview;
    return out;
}

Fighter *turok3_characters(Pack *pack)
{
    const Source *source = pack->source;
    Actors actors = actors_read(source);
    Cast cast = cast_read(source, &actors);
    Fighter *out = mem(FIGHTER_COUNT, sizeof *out);
    bool taken[FIGHTER_COUNT] = {0};
    for (size_t i = 0; i < FIGHTER_COUNT; i++) {
        int body = turok3_fighter_body(&actors, turok3_fighter_actor(source->data, i));
        NEED(!taken[body], "two fighters share the body %d", body);
        taken[body] = true;
        out[i] = write_fighter(pack, &cast, &TUROK3_FIGHTERS[i], (size_t)body);
    }
    return out;
}
