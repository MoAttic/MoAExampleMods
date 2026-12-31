/* The 17 fighters of a match of the third game: 16 bodies of the one model of all humans, and the Raptor with a model of its own.
 *
 * The cartridge lists its fighters in a table of its program. A row names the fighter, the id of its actor and the id of its model. The
 * record of the actor holds its id, its body for each of four teams, its skin and the size that the model is drawn at. A list beside the
 * model bank holds the id of each model. The bodies 17 to 30 of the human model are the weapons that a fighter holds.
 *
 * The geometry holds two sets for each body: the mesh, then its batches. A mesh is a vertex block in plain rows and, as its fifth part, one
 * node row of 112 bytes for each node, with the parent in byte 100. */
#include "core/later.h"
#include "core/limbs.h"
#include "games/turok3/turok3.h"

enum {
    TABLE = 0x100150, /* of the rows, in the image */
    ROW = 28,         /* bytes: the number of the row from 1, two masks of weapons, the name, the actor of the story, the actor of a
                         match and the model */
    ROW_NAME = 12,
    ROW_ACTOR = 20,
    ROW_MODEL = 24,
    PROGRAM = 0x80000400 - 0x1000, /* what a pointer of the program adds to the place in the image */
    MODELS_START = 0x017041DC,     /* the ids of the models, one packed table */
    MODELS_END = 0x0170486C,
    ACTOR_ID = 0x10,
    ACTOR_BODY = 0x12, /* for the first team */
    ACTOR_SIZE = 0x100,
    TEAMS = 4,
    HUMAN_JOINTS = 17,
    HUMAN_BODIES = 17,
    RAPTOR_JOINTS = 26,
};

/* A model of size 1.5 has 64 units in a metre. */
static const double UNITS_AT_ONE = 96;

static const char *const HUMAN_NAMES[HUMAN_JOINTS] = {
    "pelvis",    "thigh_r", "shin_r",     "foot_r",      "thigh_l",   "shin_l", "foot_l", "chest", "clavicle_r", "upper_arm_r",
    "forearm_r", "hand_r",  "clavicle_l", "upper_arm_l", "forearm_l", "hand_l", "head",
};
static const char *const RAPTOR_NAMES[RAPTOR_JOINTS] = {
    "pelvis", "tail_a",      "tail_b",    "tail_c", "thigh_r",  "shin_r",   "foot_r",      "toe_r",     "thigh_l",
    "shin_l", "foot_l",      "toe_l",     "chest",  "upper_arm_r", "forearm_r", "hand_r",  "claw_r_a",  "claw_r_b",
    "upper_arm_l", "forearm_l", "hand_l", "claw_l_a", "claw_l_b", "neck",   "head",        "jaw",
};

/* The clips by their numbers. The cartridge names each by an id that both models share: 1 idle, 20 treads water, 2010 runs, 2030 jumps,
 * 2050 and 2060 step aside, 2210 swims, 2630 climbs, 4400 pain and 7000 death. */
static const ClipRow HUMAN_CLIPS[] = {{"portrait", 0},     {"idle_breath", 0}, {"run", 2},       {"strafe_left", 6},
                                      {"strafe_right", 5}, {"jump", 3},        {"climb", 9},     {"swim_idle", 1},
                                      {"swim_forward", 7}, {"pain", 10},       {"death", 11}};
static const ClipRow RAPTOR_CLIPS[] = {{"portrait", 0},     {"idle_breath", 0},  {"run", 2},  {"run_back", 3}, {"jump", 4},
                                       {"swim_idle", 1},    {"swim_forward", 6}, {"pain", 9}, {"death", 10}};

static const Masses LIGHT = {.pelvis = 10, .chest = 18, .head = 4.5, .upper_arm = 1.8, .forearm = 1.2, .hand = 0.5,
                             .thigh = 7.5, .shin = 3.5, .foot = 1};
static const Masses HEAVY = {.pelvis = 12, .chest = 24, .head = 5, .upper_arm = 2.5, .forearm = 1.5, .hand = 0.6,
                             .thigh = 9, .shin = 4, .foot = 1.2};
static const Masses BEAST = {.pelvis = 24, .chest = 20, .head = 5, .upper_arm = 1.2, .forearm = 0.8, .hand = 0.4,
                             .thigh = 8, .shin = 4, .foot = 1.5};

/* A skeleton and what it can do. */
struct Build {
    const char *const *names;
    size_t joints, chest; /* chest is the first joint of the upper body, and all from it on belong to that */
    const ClipRow *clips;
    size_t clip_count, bodies;
    const char *stray, *twin, *shoulder;
    bool faces_back; /* once no joint is turned */
};
static const struct Build HUMAN = {
    HUMAN_NAMES, HUMAN_JOINTS, 7, HUMAN_CLIPS, COUNT(HUMAN_CLIPS), HUMAN_BODIES, "hand_r", "hand_l",
    "l", /* the right ring covers its own shoulder and stays on the arm */
    false,
};
static const struct Build RAPTOR = {
    RAPTOR_NAMES, RAPTOR_JOINTS, 12, RAPTOR_CLIPS, COUNT(RAPTOR_CLIPS), 1, nullptr, nullptr, nullptr, true,
};

/* The views look to both sides, as those of Rage Wars do. The bays of three show a face that the crop of the game hides: behind the plates
 * of Spawn, behind the claw of the Legionnaire and behind the snout of the Raptor. The collar of Danielle belongs to her head, so her
 * portrait moves up. */
const FighterRow TUROK3_FIGHTERS[FIGHTER_COUNT] = {
    {"danielle", "Danielle", &HUMAN, &LIGHT, {.yaw = 14, .zoom = 1}, {.zoom = 1, .up = 0.04, .yaw = 26, .clip = 12, .frame = 2}},
    {"joseph", "Joseph", &HUMAN, &LIGHT, {.yaw = -12, .zoom = 1}, {.zoom = 0.98, .yaw = -30, .pitch = 4, .clip = 8, .frame = 4}},
    {"joshua", "Joshua", &HUMAN, &HEAVY, {.yaw = 18, .zoom = 1}, {.zoom = 0.94, .yaw = 34, .clip = 2, .frame = 3}},
    {"adon", "Adon", &HUMAN, &LIGHT, {.yaw = -16, .zoom = 1}, {.zoom = 0.92, .up = 0.02, .yaw = -22, .pitch = -4, .clip = 12, .frame = 2}},
    {"spawn", "Spawn", &HUMAN, &HEAVY, {.yaw = 10, .zoom = 1.3}, {.zoom = 0.9, .up = 0.02, .yaw = 24, .clip = 8, .frame = 4}},
    {"spawn_grunt", "Spawn Grunt", &HUMAN, &HEAVY, {.yaw = 16, .zoom = 1}, {.zoom = 0.86, .yaw = 40, .pitch = 14, .clip = 9, .frame = 3}},
    {"guard", "Guard", &HUMAN, &HEAVY, {.yaw = -18, .zoom = 1}, {.zoom = 0.88, .yaw = -28, .clip = 10, .frame = 3}},
    {"warrior", "Warrior", &HUMAN, &HEAVY, {.yaw = 12, .zoom = 1}, {.zoom = 1.08, .yaw = 30, .clip = 12, .frame = 2}},
    {"ancient", "Ancient", &HUMAN, &HEAVY, {.yaw = -8, .zoom = 1}, {.zoom = 1.02, .yaw = -18, .pitch = 6, .clip = 8, .frame = 4}},
    {"scientist", "Scientist", &HUMAN, &HEAVY, {.yaw = 20, .zoom = 1}, {.zoom = 0.9, .yaw = 36, .roll = -6, .clip = 8, .frame = 4}},
    {"legionnaire", "Legionnaire", &HUMAN, &HEAVY, {.yaw = 30, .zoom = 0.9}, {.zoom = 0.5, .up = 0.16, .yaw = -28, .clip = 3, .frame = 4}},
    {"magmite", "Magmite", &HUMAN, &HEAVY, {.yaw = 8, .zoom = 1}, {.zoom = 0.55, .up = 0.06, .yaw = 24, .pitch = 10, .clip = 8, .frame = 4}},
    {"lost_one", "Lost One", &HUMAN, &HEAVY, {.yaw = 22, .zoom = 1}, {.zoom = 1, .yaw = -38, .pitch = 18, .clip = 9, .frame = 3}},
    {"infestoid", "Infestoid", &HUMAN, &HEAVY, {.yaw = -12, .zoom = 1}, {.zoom = 1.15, .right = 0.03, .yaw = -24, .pitch = 6, .clip = 8, .frame = 4}},
    {"slave", "Slave", &HUMAN, &HEAVY, {.yaw = -6, .zoom = 1}, {.zoom = 0.84, .yaw = 20, .pitch = 4, .roll = 5, .clip = 3, .frame = 4}},
    {"swat", "SWAT", &HUMAN, &HEAVY, {.yaw = 16, .zoom = 1}, {.zoom = 0.94, .yaw = 34, .clip = 12, .frame = 2}},
    {"raptor", "Raptor", &RAPTOR, &BEAST, {.yaw = -25, .zoom = 0.75, .right = -0.2}, {.zoom = 0.82, .right = 0.02, .yaw = 50, .clip = 8, .frame = 8}},
};

const char *turok3_character(size_t index) { return index < FIGHTER_COUNT ? TUROK3_FIGHTERS[index].title : nullptr; }

FighterIds turok3_fighter_ids(Bytes image, size_t row)
{
    NEED(row < FIGHTER_COUNT, "there is no fighter %zu", row);
    const char *title = TUROK3_FIGHTERS[row].title;
    size_t at = TABLE + row * ROW, name = (size_t)be32(image, at + ROW_NAME) - PROGRAM, size = strlen(title) + 1;
    Bytes listed = cut(image, name, name + size), known = {(const uint8_t *)title, size};
    NEED(be32(image, at) == row + 1 && same_bytes(listed, known), "row %zu of the fighters is not %s", row, title);
    return (FighterIds){be32(image, at + ROW_ACTOR), be32(image, at + ROW_MODEL)};
}

int turok3_fighter_actor(const Actors *actors, unsigned id)
{
    int out = -1;
    for (size_t i = 0; i < actors->records.count; i++) {
        Bytes record = actors->records.items[i];
        if (be32(record, 0) == ACTOR_PLAYER && be16(record, ACTOR_ID) == id) {
            NEED(out < 0, "two fighters have the actor id %u", id);
            out = (int)i;
        }
    }
    NEED(out >= 0, "no fighter has the actor id %u", id);
    return out;
}

unsigned turok3_fighter_body(const Actors *actors, int number)
{
    Bytes record = member(&actors->records, (size_t)number);
    unsigned body = u8(record, ACTOR_BODY);
    for (size_t team = 1; team < TEAMS; team++) {
        NEED(u8(record, ACTOR_BODY + team) == body, "actor %d has another body for team %zu", number, team);
    }
    return body;
}

/* The hides of the Raptor by the number of their pictures. A match shows the spotted one. */
static const struct {
    const char *id, *title;
    size_t skin;
} HIDES[] = {{"green", "Green", 0}, {"tiger", "Tiger", 1}, {"night", "Night", 2}, {"cyborg", "Cyborg", 3}};

/* The place of a model in the bank, from its id. */
static size_t model_place(const BytesList *ids, unsigned id)
{
    size_t found = 0, out = 0;
    for (size_t i = 0; i < ids->count; i++) {
        if (be16(ids->items[i], 0) == id) {
            out = i;
            found++;
        }
    }
    NEED(found == 1, "%zu models have the id %u", found, id);
    return out;
}

/* What the fighters share. */
typedef struct {
    Pack *pack;
    Spans objects, pictures;
    Actors actors;
    BytesList models;
} Cast;

/* The textures of the batches in the skin that the actor asks for. */
static FigureTexture *skin_textures(const Cast *cast, const Batches *batches, size_t skin, size_t *count, Json *rows)
{
    const Source *source = cast->pack->source;
    Ints used = {0};
    for (size_t i = 0; i < batches->count; i++) {
        if (batches->items[i].skin.texture != NO_TEXTURE) {
            PUSH(&used, batches->items[i].skin.texture);
        }
    }
    ints_unique(&used);
    FigureTexture *out = mem(used.count, sizeof *out);
    for (size_t i = 0; i < used.count; i++) {
        Span at = span_at(&cast->pictures, (size_t)used.items[i], "texture");
        Texture all = n64_paired_texture(cut(source->data, at.start, at.end), nullptr);
        NEED(skin < all.count, "texture %d has %zu skins and none of the number %zu", used.items[i], all.count, skin);
        out[i] = (FigureTexture){used.items[i], {all.width, all.height, all.frames + skin, 1, all.ticks}};
        json_push(rows, SOURCE_SPAN(source, at.start, at.end, {"slot", (int64_t)layout_slot(&TUROK3, "pictures")},
                                    {"index", used.items[i]}));
    }
    *count = used.count;
    return out;
}

/* Adon as the last scene of the story shows her: black, with pale eyes. That scene has a model of its own with 47 joints. All of it is one
 * plain black picture, but for the eyes, which are triangles without a picture. So the look is the body of the fighter in that picture, with
 * those eyes on her face. */
enum { DARK_MODEL = 571, DARK_EYE_FACES = 8 };
static const double EYE_SIDE = 2.37, EYE_AHEAD = 6.52, EYE_LOW = 4.97; /* the irises on her head joint, in units of the source */
static const double EYE_PROUD = 0.6; /* how far the eyes stand before the face, so that it hides no part of them */

/* The eyes moved from the scene to the head joint. The figure faces -y with z up, so its left is +x. */
static Batch eyes_on(const Batch *eyes, const Place *world, int head)
{
    Vec middle = {0}, ahead = {0}, sides[2] = {0};
    size_t counts[2] = {0};
    Batch out = *eyes;
    out.corners = mem(eyes->corner_count, sizeof *out.corners);
    for (size_t i = 0; i < eyes->corner_count; i++) {
        const Corner *corner = &eyes->corners[i];
        const Place joint = world[corner->joint];
        out.corners[i] = (Corner){.joint = head, .position = vec_add(joint.at, quat_rotate(joint.turn, corner->position)),
                                  .normal = quat_rotate(joint.turn, corner->normal)};
        middle = vec_add(middle, vec_scaled(out.corners[i].position, 1 / (double)eyes->corner_count));
        ahead = vec_add(ahead, out.corners[i].normal);
    }
    const Vec left = vec_cross((Vec){{0, 0, 1}}, ahead);
    for (size_t i = 0; i < eyes->corner_count; i++) {
        const int side = vec_dot(vec_minus(out.corners[i].position, middle), left) > 0;
        sides[side] = vec_add(sides[side], out.corners[i].position);
        counts[side]++;
    }
    NEED(counts[0] && counts[1], "the eyes of the scene do not lie on two sides");
    const Vec apart = vec_minus(vec_scaled(sides[1], 1 / (double)counts[1]), vec_scaled(sides[0], 1 / (double)counts[0]));
    const Vec across = vec_scaled(apart, 1 / vec_length(apart)), over = vec_cross(ahead, across), up = vec_scaled(over, 1 / vec_length(over));
    const Vec front = vec_cross(across, up);
    const Vec centre = vec_scaled(vec_add(vec_scaled(sides[1], 1 / (double)counts[1]), vec_scaled(sides[0], 1 / (double)counts[0])), 0.5);
    const double scale = 2 * EYE_SIDE / vec_length(apart);
    for (size_t i = 0; i < out.corner_count; i++) {
        const Vec from = vec_scaled(vec_minus(out.corners[i].position, centre), scale), normal = out.corners[i].normal;
        out.corners[i].position = (Vec){{vec_dot(from, across), -vec_dot(from, front) - EYE_AHEAD - EYE_PROUD, vec_dot(from, up) - EYE_LOW}};
        out.corners[i].normal = (Vec){{vec_dot(normal, across), -vec_dot(normal, front), vec_dot(normal, up)}};
    }
    return out;
}

static Costume dark_look(const Cast *cast, const Figure *figure, Json *rows)
{
    const Source *source = cast->pack->source;
    Span span = span_at(&cast->objects, DARK_MODEL, "object");
    BytesList parts = members(cut(source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    BytesList mesh = members(member(&geometry, 0)), commands = members(member(&geometry, 1));
    N64Vertices block = n64_vertices(plain(member(&mesh, 0)), TUROK3.planes);
    const Batches scene = n64_batches(&block, &commands, TUROK3.flag_word, TUROK3.colour_word, nullptr);
    Bytes nodes = plain(member(&mesh, 4));
    const size_t stride = be32(nodes, 0), joints = be32(nodes, 4);
    int *parents = mem(joints, sizeof *parents);
    for (size_t i = 0; i < joints; i++) {
        unsigned parent = u8(nodes, 8 + i * stride + 100);
        parents[i] = parent == 0xFF ? -1 : (int)parent;
    }
    const Place *pose = later_clips(member(&parts, 2), &(ClipRow){"scene", 0}, 1)->frames.items[0];
    const Place *world = world_of(parents, pose, joints);
    const int head = joint_index(figure->joints, figure->joint_count, figure->head);
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK3, "objects")}, {"index", DARK_MODEL}));
    size_t count, eyes = 0;
    Batches painted = {0};
    FigureTexture *black = skin_textures(cast, &scene, 0, &count, rows);
    NEED(count == 1, "the scene paints her with %zu pictures", count);
    for (size_t i = 0; i < figure->batches.count; i++) {
        Batch batch = figure->batches.items[i];
        batch.corners = mem(batch.corner_count, sizeof *batch.corners);
        memcpy(batch.corners, figure->batches.items[i].corners, batch.corner_count * sizeof *batch.corners);
        batch.skin.texture = black->number;
        PUSH(&painted, batch);
    }
    for (size_t i = 0; i < scene.count; i++) {
        if (scene.items[i].skin.texture == NO_TEXTURE) {
            NEED(!eyes, "the eyes of the scene lie in two batches");
            eyes = scene.items[i].faces.count;
            PUSH(&painted, eyes_on(&scene.items[i], world, head));
        }
    }
    NEED(eyes == DARK_EYE_FACES, "the eyes of the scene have %zu faces", eyes);
    return (Costume){.id = "dark", .title = "Dark Adon", .batches = painted, .textures = black, .texture_count = 1};
}

static Fighter write_fighter(const Cast *cast, const FighterRow *row, FighterIds ids)
{
    const Source *source = cast->pack->source;
    const struct Build *build = row->build;
    int number = turok3_fighter_actor(&cast->actors, ids.actor), skin = actor_variation(&cast->actors, number);
    unsigned body = turok3_fighter_body(&cast->actors, number);
    double size = be_float(member(&cast->actors.records, (size_t)number), ACTOR_SIZE);
    NEED(body < build->bodies, "%s wears the body %u, which is no body of a fighter", row->id, body);
    NEED(size > 0 && skin >= 0, "%s has the size %g and the skin %d", row->id, size, skin);
    size_t place = model_place(&cast->models, ids.model);
    Span span = span_at(&cast->objects, place, "object");
    BytesList parts = members(cut(source->data, span.start, span.end)), geometry = members(member(&parts, 1));
    BytesList mesh = members(member(&geometry, 2 * body)), commands = members(member(&geometry, 2 * body + 1));
    N64Vertices block = n64_vertices(plain(member(&mesh, 0)), TUROK3.planes);
    Bytes nodes = plain(member(&mesh, 4));
    size_t stride = be32(nodes, 0);
    NEED(be32(nodes, 4) == build->joints, "%s has %u joints and not %zu", row->id, be32(nodes, 4), build->joints);
    int *parents = mem(build->joints, sizeof *parents);
    for (size_t i = 0; i < build->joints; i++) {
        unsigned parent = u8(nodes, 8 + i * stride + 100);
        parents[i] = parent == 0xFF ? -1 : (int)parent;
    }
    Json *rows = json_list();
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK3, "objects")},
                                {"index", (int64_t)place}));
    json_push(rows, source_span_of(source, TABLE, TABLE + FIGHTER_COUNT * ROW, nullptr, 0));
    json_push(rows, source_span_of(source, MODELS_START, MODELS_END, nullptr, 0));
    json_push(rows, cast->actors.source);
    Figure figure = {.id = row->id, .title = row->title, .metres = size / UNITS_AT_ONE, .joints = build->names, .parents = parents,
                     .joint_count = build->joints,
                     .batches = n64_batches(&block, &commands, TUROK3.flag_word, TUROK3.colour_word, nullptr),
                     .clips = later_clips(member(&parts, 2), build->clips, build->clip_count), .clip_count = build->clip_count,
                     .hand = "hand_r", .head = "head", .chest = "chest", .upper = build->names + build->chest,
                     .upper_count = build->joints - build->chest, .lower = build->names + 1, .lower_count = build->chest - 1,
                     .stray = build->stray, .twin = build->twin, .shoulder = build->shoulder, .bodies = human_bodies(row->masses),
                     .body_count = BODY_COUNT, .faces_back = build->faces_back, .cuts = CUTS_FLESH,
                     .face = &row->face};
    limbs_check_arms(&figure);
    figure.still = still_of(row->id, &row->face, &later_clips(member(&parts, 2), &(ClipRow){"portrait", row->face.clip}, 1)->frames,
                            figure.joint_count);
    const Place *idle = figure.clips[1].frames.items[0];
    for (size_t i = 0; i < figure.clip_count; i++) {
        limbs_stand_in_place(&figure.clips[i].frames, idle, 0, !strcmp(figure.clips[i].name, "climb"));
    }
    figure.textures = skin_textures(cast, &figure.batches, (size_t)skin, &figure.texture_count, rows);
    Costume looks[COUNT(HIDES)];
    if (build == &RAPTOR) {
        for (size_t i = 0; i < COUNT(HIDES); i++) {
            size_t count;
            const FigureTexture *worn = skin_textures(cast, &figure.batches, HIDES[i].skin, &count, json_list());
            Texture *pictures = mem(count, sizeof *pictures);
            for (size_t k = 0; k < count; k++) {
                pictures[k] = worn[k].picture;
            }
            looks[i] = costume_of(&figure, HIDES[i].id, HIDES[i].title, pictures, (int)i + 1);
        }
        figure.costumes = looks;
        figure.costume_count = COUNT(HIDES);
    }
    if (!strcmp(row->id, "adon")) {
        looks[0] = dark_look(cast, &figure, rows);
        figure.costumes = looks;
        figure.costume_count = 1;
    }
    Fighter out = figure_write(cast->pack, &figure, rows);
    out.preview = &row->preview;
    return out;
}

Fighter *turok3_characters(Pack *pack)
{
    const Source *source = pack->source;
    Cast cast = {.pack = pack, .objects = layout_bank(&TUROK3, source, "objects"), .actors = actors_read(source),
                 .pictures = layout_bank(&TUROK3, source, "pictures"),
                 .models = rows(cut(source->data, MODELS_START, MODELS_END), 2)};
    NEED(cast.models.count == cast.objects.count, "%zu ids name %zu models", cast.models.count, cast.objects.count);
    Fighter *out = mem(FIGHTER_COUNT, sizeof *out);
    for (size_t i = 0; i < FIGHTER_COUNT; i++) {
        out[i] = write_fighter(&cast, &TUROK3_FIGHTERS[i], turok3_fighter_ids(source->data, i));
    }
    return out;
}
