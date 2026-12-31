/* The ten fighters of the matches of the second game. All are variants of object 83 of the model bank and share its joints and clips.
 *
 * The actors 29 to 38 are the players 0 to 9, in the order of the names on the select screen. Byte 13 of an actor is the number of the
 * player, byte 14 its variant and byte 18 the picture that it shows of each texture. The variants 10 to 19 are weapons in the hand. The
 * players 10 and 11, the raptor and the monkey, have no name and no place on that screen, so nobody picks them.
 *
 * The geometry holds a vertex block for each variant in byte planes, a set of batches for each variant and one node row of 112 bytes for
 * each node, with the parent in byte 100. A vertex is local to the node that a batch command selects.
 *
 * Six fighters have a body of the story with two to six times the faces, which they wear on the joints of object 83. */
#include "core/later.h"
#include "core/limbs.h"
#include "games/turok2/turok2.h"

enum { OBJECT = 83, JOINTS = 24, FIRST_ACTOR = 29, PLAYER_AT = 13, VARIANT_AT = 14, PICTURE_AT = 18 };

static const char *const NAMES[JOINTS] = {
    "root",       "pelvis",      "thigh_r",   "shin_r", "foot_r",     "toe_r",       "thigh_l",   "shin_l",
    "foot_l",     "toe_l",       "spine",     "chest",  "neck",       "head",        "head_end",  "clavicle_r",
    "upper_arm_r", "forearm_r",  "hand_r",    "clavicle_l", "upper_arm_l", "forearm_l", "hand_l", "hand_l_end",
};

/* Chosen by eye and by the path of the planted foot. The third game kept the clips 1, 8 and 14 and names them: treads water, swims and
 * climbs. A foot that stands goes ahead in the clip 3, so the body runs back. Of the 29, the others crouch, swim back, hold a ladder,
 * and hurt and die in other ways. None swings, stabs or throws. */
static const ClipRow CLIPS[] = {{"portrait", 0}, {"idle_breath", 0}, {"run", 2},        {"run_back", 3}, {"strafe_left", 6}, {"strafe_right", 7},
                                {"jump", 4},     {"climb", 14},      {"swim_idle", 1}, {"swim_forward", 8}, {"pain", 17},    {"death", 18}};
/* Metres of a hand, as the hold of a weapon counts it. */
static const double HAND = 0.08;
static const char *const LEVEL[] = {"climb", "swim_idle", "swim_forward"}; /* the clips that do not stand on the ground */

static const Masses MAN = {.pelvis = 12, .chest = 24, .head = 5, .upper_arm = 2.5, .forearm = 1.5, .hand = 0.6, .thigh = 9, .shin = 4,
                           .foot = 1.2};
static const Masses WOMAN = {.pelvis = 10, .chest = 18, .head = 4.5, .upper_arm = 1.8, .forearm = 1.2, .hand = 0.5, .thigh = 7.5,
                             .shin = 3.5, .foot = 1};
static const Masses BRUTE = {.pelvis = 18, .chest = 38, .head = 7, .upper_arm = 5, .forearm = 3, .hand = 1.2, .thigh = 13, .shin = 7,
                             .foot = 2.5};

/* In the order of the players. The catalog names each. The views look to both sides, as those of Rage Wars do. The crop of the game takes
 * shoulders that stand as high as a head for the head, so the bays of those fighters have a zoom of their own. */
static const FighterRow ROSTER[] = {
    {"turok", &MAN, {.yaw = -14, .zoom = 1}, {.zoom = 0.95, .yaw = -26, .roll = 4, .clip = 2, .frame = 3}},
    {"adon", &WOMAN, {.yaw = 18, .zoom = 1}, {.zoom = 0.86, .up = 0.02, .yaw = 32, .pitch = -4, .clip = 3, .frame = 6}},
    {"gant", &BRUTE, {.yaw = 12, .zoom = 1}, {.zoom = 0.7, .yaw = 38, .clip = 10, .frame = 5}},
    {"flesh_eater", &BRUTE, {.yaw = -10, .zoom = 0.78}, {.zoom = 0.78, .yaw = -30, .pitch = 6, .clip = 9, .frame = 5}},
    {"purr_lin", &BRUTE, {.yaw = 14, .zoom = 1.5, .up = 0.08}, {.zoom = 0.74, .up = 0.04, .yaw = 24, .pitch = 6, .clip = 3, .frame = 6}},
    {"end_trail", &BRUTE, {.yaw = 18, .zoom = 1.1}, {.zoom = 0.62, .up = 0.04, .yaw = 34, .clip = 3, .frame = 6}},
    {"fireborn", &BRUTE, {.yaw = -8, .zoom = 1.1}, {.zoom = 0.55, .up = 0.02, .yaw = -14, .pitch = 4, .clip = 9, .frame = 5}},
    {"iggy", &MAN, {.yaw = 10, .zoom = 1}, {.zoom = 0.9, .yaw = 18, .pitch = 4, .roll = 4, .clip = 9, .frame = 5}},
    {"campaigner", &MAN, {.yaw = 6, .zoom = 1}, {.zoom = 0.75, .up = 0.06, .yaw = 22, .pitch = 8, .clip = 2, .frame = 3}},
    {"telset", &MAN, {.yaw = -18, .zoom = 1}, {.zoom = 0.92, .yaw = -32, .clip = 10, .frame = 5}},
};

/* The joints of a side run from the body outward, right before left. The left arm of End Trail ends in a drill, so it ends in the forearm.
 * The sword of Purr-Lin hangs on a joint of its own, and the cannon of the Flesh Eater on two and in three textures. */
const StoryLook TUROK2_STORY[STORY_LOOKS] = {
    {"turok", 80, 38, false, {0, 10, 14, {{1, 2, 3}, {5, 6, 7}}, {{18, 19, 20, 21}, {28, 29, 30, 31}}, {0}, {0}, 0, 0}},
    {"adon", 323, 72, false, {1, 15, 50, {{8, 9, 10}, {67, 68, 69}}, {{36, 37, 38, 39}, {20, 21, 22, 23}}, {0}, {0}, 0, 0}},
    {"end_trail", 103, 23, false, {0, 7, 19, {{4, 5, 6}, {1, 2, 3}}, {{11, 12, 13, 14}, {8, 9, 10, -1}}, {0}, {0}, 0, 0}},
    {"purr_lin", 118, 24, true, {0, 7, 23, {{1, 2, 3}, {4, 5, 6}}, {{8, 9, 10, 11}, {16, 17, 18, 19}}, {15}, {0}, 0, 0}},
    {"flesh_eater", 110, 22, false, {0, 7, 19, {{4, 5, 6}, {1, 2, 3}}, {{12, 13, 14, 15}, {8, 9, 10, 11}}, {16, 17}, {671, 673, 1678}, 0, 0}},
    {"fireborn", 107, 24, false, {0, 7, 20, {{4, 5, 6}, {1, 2, 3}}, {{13, 14, 15, 16}, {8, 9, 10, 11}}, {0}, {0}, 0, 0}},
};

const FighterRow *turok2_roster(size_t *count)
{
    *count = COUNT(ROSTER);
    return ROSTER;
}

const char *turok2_character(size_t index)
{
    const Json *names = json_get(turok2_catalog(TUROK2.sha256), "characters");
    return index < COUNT(ROSTER) ? json_get_text(names->items[index], "name") : nullptr;
}

PlayerLook turok2_player(Bytes actor, size_t player)
{
    NEED(be32(actor, 0) == ACTOR_PLAYER && u8(actor, PLAYER_AT) == player, "an actor is not the player %zu", player);
    return (PlayerLook){u8(actor, VARIANT_AT), n64_variation(actor, PICTURE_AT)};
}

/* The ends of the feet, of the head and of the left hand. */
static const int ENDS[] = {5, 9, 14, 23};

void turok2_fold_ends(Figure *figure)
{
    for (size_t e = 0; e < COUNT(ENDS); e++) {
        int end = ENDS[e];
        Place held = figure->clips[0].frames.items[0][end];
        bool used = false;
        for (size_t i = 0; i < figure->batches.count; i++) {
            for (size_t k = 0; k < figure->batches.items[i].corner_count; k++) {
                Corner *corner = &figure->batches.items[i].corners[k];
                if (corner->joint == end) {
                    used = true;
                    corner->joint = figure->parents[end];
                    corner->position = vec_add(held.at, quat_rotate(held.turn, corner->position));
                    corner->normal = quat_rotate(held.turn, corner->normal);
                }
            }
        }
        for (size_t i = 0; used && i < figure->clip_count; i++) {
            for (size_t f = 0; f < figure->clips[i].frames.count; f++) {
                Place now = figure->clips[i].frames.items[f][end];
                double same = 0;
                for (int k = 0; k < 4; k++) {
                    same += now.turn.v[k] * held.turn.v[k];
                }
                NEED(vec_apart(now.at, held.at) < 0.01 && same * same > 0.9998, "%s: %s bends in %s, so its mesh cannot move to %s",
                     figure->id, figure->joints[end], figure->clips[i].name, figure->joints[figure->parents[end]]);
            }
        }
    }
}

static bool same_vertex(const Corner *a, const Corner *b)
{
    return a->joint == b->joint && !memcmp(&a->position, &b->position, sizeof a->position) &&
           !memcmp(&a->normal, &b->normal, sizeof a->normal);
}

/* The sum of the faces around a vertex, each as long as twice its area, on the side that its corners run about. */
static Vec faces_around(const Batches *batches, const Place *bind, const Corner *vertex)
{
    Vec out = {0};
    for (size_t i = 0; i < batches->count; i++) {
        const Batch *batch = &batches->items[i];
        for (size_t f = 0; f < batch->faces.count; f++) {
            const int *face = batch->faces.items[f].corner;
            bool touches = false;
            Vec at[3];
            for (int k = 0; k < 3; k++) {
                const Corner *corner = &batch->corners[face[k]];
                touches = touches || same_vertex(corner, vertex);
                at[k] = vec_add(bind[corner->joint].at, quat_rotate(bind[corner->joint].turn, corner->position));
            }
            out = touches ? vec_add(out, vec_cross(vec_minus(at[1], at[0]), vec_minus(at[2], at[0]))) : out;
        }
    }
    return out;
}

void turok2_face_out(Figure *figure)
{
    static const double GRAZING = 0.2; /* the sine of the angle in which a normal along a face stays as it is */
    const Place *bind = world_of(figure->parents, figure->clips[0].frames.items[0], figure->joint_count);
    const Batches *batches = &figure->batches;
    bool **inward = mem(batches->count, sizeof *inward);
    for (size_t i = 0; i < batches->count; i++) {
        const Batch *batch = &batches->items[i];
        inward[i] = mem(batch->corner_count, sizeof **inward);
        for (size_t k = 0; k < batch->corner_count; k++) {
            const Corner *corner = &batch->corners[k];
            Vec faces = faces_around(batches, bind, corner), normal = quat_rotate(bind[corner->joint].turn, corner->normal);
            inward[i][k] = vec_dot(faces, normal) < -GRAZING * vec_length(faces) * vec_length(normal);
        }
    }
    for (size_t i = 0; i < batches->count; i++) {
        for (size_t k = 0; k < batches->items[i].corner_count; k++) {
            Corner *corner = &batches->items[i].corners[k];
            corner->normal = inward[i][k] ? vec_scaled(corner->normal, -1) : corner->normal;
        }
    }
}

/* Leaves each texture the one picture that the player shows. Iggy has a texture with 17 faces. */
static void pick_pictures(const Cart *cart, FigureTexture *textures, size_t count, int picture)
{
    for (size_t i = 0; i < count; i++) {
        if (textures[i].picture.count == 1) {
            continue;
        }
        Span at = span_at(&cart->pictures.bank, (size_t)textures[i].number, "texture");
        Texture all = n64_paired_texture(cut(cart->source->data, at.start, at.end), nullptr);
        NEED(picture >= 0 && (size_t)picture < all.count, "the player shows the picture %d of %zu", picture, all.count);
        textures[i].picture = (Texture){all.width, all.height, all.frames + picture, 1, all.ticks};
    }
}

/* A look for each other picture that a texture of the figure holds. */
static void add_faces(const Cart *cart, Figure *figure, size_t shown)
{
    Texture *all = mem(figure->texture_count, sizeof *all);
    size_t count = 1;
    for (size_t i = 0; i < figure->texture_count; i++) {
        Span at = span_at(&cart->pictures.bank, (size_t)figure->textures[i].number, "texture");
        all[i] = n64_paired_texture(cut(cart->source->data, at.start, at.end), nullptr);
        count = all[i].count > count ? all[i].count : count;
    }
    figure->costumes = mem(count, sizeof *figure->costumes);
    for (size_t face = 0; face < count; face++) {
        if (face == shown || count == 1) {
            continue;
        }
        Texture *pictures = mem(figure->texture_count, sizeof *pictures);
        for (size_t i = 0; i < figure->texture_count; i++) {
            pictures[i] = figure->textures[i].picture;
            pictures[i].frames = all[i].count > 1 ? all[i].frames + face : pictures[i].frames;
        }
        const int number = (int)++figure->costume_count;
        figure->costumes[number - 1] = costume_of(figure, text("face_%d", number + 1), text("Face %d", number + 1), pictures, number);
    }
}

/* One variant of an object with the parents of its joints. */
typedef struct {
    Batches batches;
    int *parents;
    size_t joints;
} Mesh;

static Mesh read_mesh(const BytesList *parts, size_t variant)
{
    BytesList geometry = members(member(parts, 1));
    BytesList blocks = members(member(&geometry, 0)), variants = members(member(&geometry, 2));
    BytesList commands = members(member(&variants, variant)), nodes = members(member(&geometry, 3));
    N64Vertices block = n64_vertices(plain(member(&blocks, variant)), true);
    Mesh out = {n64_batches(&block, &commands, TUROK2.flag_word, TUROK2.colour_word, nullptr), mem(nodes.count, sizeof *out.parents), nodes.count};
    for (size_t i = 0; i < nodes.count; i++) {
        BytesList node = members(nodes.items[i]);
        unsigned parent = u8(plain(member(&node, 1)), 100);
        out.parents[i] = parent == 0xFF ? -1 : (int)parent;
    }
    return out;
}

/* Gives a fighter the body of the story, if it has one. That of the matches is a look beside it. */
static void wear_story(const Cart *cart, Figure *figure, Json *rows)
{
    const StoryLook *look = nullptr;
    for (size_t i = 0; i < STORY_LOOKS; i++) {
        look = !strcmp(TUROK2_STORY[i].fighter, figure->id) ? &TUROK2_STORY[i] : look;
    }
    if (!look) {
        return;
    }
    NEED(!figure->costume_count, "%s has further looks beside its body of the story", figure->id);
    const Source *source = cart->source;
    const Span span = span_at(&cart->objects, (size_t)look->object, "object");
    BytesList parts = members(cut(source->data, span.start, span.end));
    const Mesh mesh = read_mesh(&parts, 0);
    NEED(mesh.joints == look->joints, "the story object %d has %zu joints and not %zu", look->object, mesh.joints, look->joints);
    const Place *first = later_clips(member(&parts, 2), &(ClipRow){"story", 0}, 1)->frames.items[0];
    Place *pose = mem(mesh.joints, sizeof *pose), *straight = mem(figure->joint_count, sizeof *straight);
    for (size_t i = 0; i < mesh.joints; i++) {
        pose[i] = (Place){first[i].at, look->posed ? first[i].turn : NO_TURN};
    }
    for (size_t i = 0; i < figure->joint_count; i++) {
        straight[i] = (Place){figure->clips[1].frames.items[0][i].at, NO_TURN};
    }
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", 0}, {"index", look->object}));
    figure->costumes = mem(1, sizeof *figure->costumes);
    figure->costumes[figure->costume_count++] = (Costume){.id = "classic", .title = "Classic", .batches = figure->batches,
                                                          .textures = figure->textures, .texture_count = figure->texture_count};
    const SwingGoal goal = {.names = figure->joints, .stands = world_of(figure->parents, straight, figure->joint_count),
                            .idle = world_of(figure->parents, figure->clips[1].frames.items[0], figure->joint_count), .count = figure->joint_count,
                            .worn = &figure->costumes[0].batches, .hand = HAND / figure->metres, .hand_skin = true};
    figure->batches = swing_onto(&look->rig, &mesh.batches, mesh.parents, pose, mesh.joints, &goal);
    turok2_face_out(figure);
    FigureTexture *textures = later_textures(source, &cart->pictures.bank, &figure->batches, &figure->texture_count, rows);
    pick_pictures(cart, textures, figure->texture_count, 0);
    figure->textures = textures;
}

static Fighter add_fighter(Pack *pack, const Cart *cart, size_t player)
{
    const Source *source = pack->source;
    const FighterRow *row = &ROSTER[player];
    const PlayerLook look = turok2_player(member(&cart->actors, FIRST_ACTOR + player), player);
    const Json *facts = json_get(turok2_catalog(source->sha256), "characters")->items[player];
    NEED(json_get_int(facts, "actor") == (int64_t)(FIRST_ACTOR + player) && json_get_int(facts, "variant") == (int64_t)look.variant,
         "the catalog gives %s another actor or variant than the cartridge", row->id);
    Span span = span_at(&cart->objects, OBJECT, "object");
    Json *rows = json_list();
    json_push(rows, SOURCE_SPAN(source, span.start, span.end, {"slot", 0}, {"index", OBJECT}));
    json_push(rows, json_copy(cart->actor_source));
    BytesList parts = members(cut(source->data, span.start, span.end));
    const Mesh mesh = read_mesh(&parts, look.variant);
    NEED(mesh.joints == JOINTS, "the figure has %zu joints and not %d", mesh.joints, JOINTS);
    Figure figure = {.id = row->id, .title = json_get_text(facts, "name"), .metres = 1 / 128.0, .joints = NAMES, .parents = mesh.parents,
                     .joint_count = JOINTS, .batches = mesh.batches,
                     .clips = later_clips(member(&parts, 2), CLIPS, COUNT(CLIPS)), .clip_count = COUNT(CLIPS), .hand = "hand_r",
                     .head = "head", .chest = "chest", .upper = NAMES + 10, .upper_count = JOINTS - 10, .lower = NAMES + 2,
                     .lower_count = 8, .stray = "hand_r", .twin = "hand_l", .bodies = human_bodies(row->masses),
                     .body_count = BODY_COUNT, .cuts = CUTS_FLESH, .face = &row->face};
    limbs_check_arms(&figure);
    figure.still = still_of(row->id, &row->face, &later_clips(member(&parts, 2), &(ClipRow){"portrait", row->face.clip}, 1)->frames,
                            figure.joint_count);
    const Place *idle = figure.clips[1].frames.items[0];
    for (size_t i = 0; i < figure.clip_count; i++) {
        if (text_index(LEVEL, COUNT(LEVEL), figure.clips[i].name) >= 0) {
            limbs_stand_in_place(&figure.clips[i].frames, idle, joint_index(NAMES, JOINTS, "pelvis"), true);
        }
    }
    turok2_fold_ends(&figure);
    turok2_face_out(&figure);
    FigureTexture *textures = later_textures(source, &cart->pictures.bank, &figure.batches, &figure.texture_count, rows);
    pick_pictures(cart, textures, figure.texture_count, look.picture);
    figure.textures = textures;
    if (!strcmp(row->id, "iggy")) {
        add_faces(cart, &figure, (size_t)look.picture);
    }
    wear_story(cart, &figure, rows);
    Fighter out = figure_write(pack, &figure, rows);
    out.preview = &row->preview;
    return out;
}

Fighters turok2_characters(Pack *pack, const Cart *cart)
{
    Fighters out = {0};
    for (size_t i = 0; i < COUNT(ROSTER); i++) {
        PUSH(&out, add_fighter(pack, cart, i));
    }
    return out;
}
