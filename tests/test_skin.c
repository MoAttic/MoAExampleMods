/* The files of a figure: the ragdoll names the joint of a body between two bones, and the rig stands straight. */
#include <math.h>

#include "core/audit.h"
#include "core/catalog.h"
#include "core/clip_patch.h"
#include "core/files.h"
#include "core/limbs.h"
#include "core/schema.h"
#include "core/skin.h"
#include "core/stance.h"
#include "test.h"

enum { JOINTS = 15 };

static const char *const NAMES[JOINTS] = {"pelvis",      "chest",     "head",   "upper_arm_l", "forearm_l", "hand_l",  "upper_arm_r", "forearm_r",
                                          "hand_r",      "thigh_l",   "shin_l", "foot_l",      "thigh_r",   "shin_r",  "foot_r"};
static const int PARENTS[JOINTS] = {-1, 0, 1, 1, 3, 4, 1, 6, 7, 0, 9, 10, 0, 12, 13};
/* The way from the joint above, in the units of the source: z up and facing -y. */
static const Vec WAYS[JOINTS] = {{{0, 0, 100}}, {{0, 0, 20}},  {{0, 0, 40}},    {{18, 0, 30}}, {{0, 0, -30}},
                                 {{0, 0, -28}}, {{-18, 0, 30}}, {{0, 0, -30}},  {{0, 0, -28}}, {{10, 0, -5}},
                                 {{0, 0, -45}}, {{0, 0, -42}}, {{-10, 0, -5}}, {{0, 0, -45}}, {{0, 0, -42}}};

/* A figure with a triangle on each joint, whose idle clip holds both elbows at a right angle and kneels a little. */
static Figure made_figure(void)
{
    static const Masses masses = {10, 20, 5, 2, 1, 0.5, 8, 4, 1};
    static const char *const upper[] = {"chest"}, *const lower[] = {"thigh_l"};
    Figure out = {.id = "made", .title = "Made", .metres = 0.01, .joints = NAMES, .parents = PARENTS, .joint_count = JOINTS,
                  .hand = "hand_r", .head = "head", .chest = "chest", .upper = upper, .upper_count = 1, .lower = lower,
                  .lower_count = 1, .bodies = human_bodies(&masses), .body_count = BODY_COUNT, .cuts = CUTS_NONE};
    Place *idle = mem(JOINTS, sizeof *idle);
    for (int j = 0; j < JOINTS; j++) {
        idle[j] = (Place){WAYS[j], NO_TURN};
        Batch batch = {.skin = {.texture = NO_TEXTURE}, .colour = {255, 255, 255, 255}, .corners = mem(3, sizeof(Corner)), .corner_count = 3};
        for (int k = 0; k < 3; k++) {
            batch.corners[k] = (Corner){.joint = j, .position = {{k == 1 ? 4 : 0, 0, k == 2 ? 4 : 0}}, .normal = {{0, -1, 0}}};
        }
        PUSH(&batch.faces, ((Face){{0, 1, 2}}));
        PUSH(&out.batches, batch);
    }
    const double half = sqrt(0.5);
    idle[4].turn = idle[7].turn = (Quat){{-half, 0, 0, half}};
    idle[10].turn = idle[13].turn = (Quat){{sin(0.3), 0, 0, cos(0.3)}};
    out.clips = mem(1, sizeof *out.clips);
    out.clip_count = 1;
    out.clips[0] = (FigureClip){.name = "idle_breath"};
    PUSH(&out.clips[0].frames, idle);
    return out;
}

/* A pack with the files of a figure and a listing that names it. */
static Pack written(Figure *figure)
{
    static Source source;
    source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Json *rows = json_list();
    json_push(rows, JSON_NEW({"overlay", json_text("overlays/demo/made")}));
    Fighter fighter = figure_write(&pack, figure, rows);
    catalog_add(&pack, "rompack", "Demo", &fighter, 1, &(Arenas){0});
    return pack;
}

static void every_bone_names_its_joint_and_holds_no_limit(void)
{
    static const char *const wanted[JOINTS] = {"root", "spine", "neck", "shoulder", "elbow", "wrist", "hip", "knee", "ankle",
                                               "shoulder", "elbow", "wrist", "hip", "knee", "ankle"};
    Figure figure = made_figure();
    Pack pack = written(&figure);
    const Json *doll = pack_json(&pack, "data/demo/made/ragdoll.json"), *bones = json_get(doll, "joints");
    CHECK(!strcmp(json_get_text(doll, "schema"), "motech.ragdoll/1") && bones->count == JOINTS);
    for (size_t i = 0; i < bones->count; i++) {
        const Json *bone = bones->items[i];
        CHECK(!strcmp(json_get_text(bone, "anatomy"), wanted[i]));
        CHECK(!json_find(bone, "kind") && !json_find(bone, "swing") && !json_find(bone, "twist_min") && !json_find(bone, "twist_max"));
        if (!strcmp(wanted[i], "elbow") || !strcmp(wanted[i], "knee")) {
            const Json *above = bones->items[json_get_int(bone, "parent")];
            CHECK(!strcmp(json_get_text(above, "anatomy"), wanted[i][0] == 'e' ? "shoulder" : "hip"));
        }
    }
}

/* Where the joints of a written rig stand, in metres, y up and facing +z. */
static const Place *standing(const Pack *pack)
{
    const Json *rig = pack_json(pack, "data/demo/made/rig.json"), *joints = json_get(rig, "joints");
    CHECK(!strcmp(json_get_text(rig, "schema"), "motech.rig/1") && joints->count == JOINTS);
    Place *local = mem(JOINTS, sizeof *local);
    for (size_t i = 0; i < JOINTS; i++) {
        json_numbers(json_get(joints->items[i], "position"), local[i].at.v, 3);
        json_numbers(json_get(joints->items[i], "rotation"), local[i].turn.v, 4);
    }
    return world_of(PARENTS, local, JOINTS);
}

static void a_rig_stands_straight_and_not_as_it_idles(void)
{
    Figure figure = made_figure();
    Pack pack = written(&figure);
    const Place *at = standing(&pack);
    CHECK(fabs(at[0].at.v[1] - 1) < 1e-6 && at[2].at.v[1] > at[1].at.v[1]);
    CHECK(vec_apart(at[5].at, (Vec){{0.18, 0.92, 0}}) < 1e-6 && vec_apart(at[8].at, (Vec){{-0.18, 0.92, 0}}) < 1e-6);
    CHECK(vec_apart(at[11].at, (Vec){{0.1, 0.08, 0}}) < 1e-6 && vec_apart(at[14].at, (Vec){{-0.1, 0.08, 0}}) < 1e-6);
}

/* Limbs that are raised, rolled about themselves and bent come to hang straight. A little bend after that has to go the way of a body. */
static void bent_and_rolled_limbs_come_to_hang_straight(void)
{
    static const int upper[] = {3, 6, 9, 12};
    const Vec down = {{0, 0, -1}}, front = {{0, -1, 0}};
    Place pose[JOINTS];
    for (int j = 0; j < JOINTS; j++) {
        pose[j] = (Place){WAYS[j], NO_TURN};
    }
    for (int i = 0; i < 4; i++) {
        double bend = i < 2 ? -0.9 : 0.6, lift = 0.4 + 0.3 * i;
        Quat raised = {{0, sin(lift), 0, cos(lift)}}, rolled = {{0, 0, sin(0.3 * i), cos(0.3 * i)}};
        pose[upper[i]].turn = quat_multiply(raised, rolled);
        pose[upper[i] + 1].turn = (Quat){{sin(bend), 0, 0, cos(bend)}}; /* about x: an arm to the front and a shin to the back */
    }
    Place *stands = stance_of_limbs(NAMES, PARENTS, JOINTS, pose, down, front);
    const Place *at = world_of(PARENTS, stands, JOINTS);
    for (int i = 0; i < 4; i++) {
        int j = upper[i];
        double length = vec_apart(at[j].at, at[j + 1].at) + vec_apart(at[j + 1].at, at[j + 2].at);
        CHECK(vec_apart(at[j + 2].at, vec_add(at[j].at, vec_scaled(down, length))) < 1e-6);
        double bend = i < 2 ? -0.1 : 0.1;
        stands[j + 1].turn = quat_multiply(stands[j + 1].turn, (Quat){{sin(bend), 0, 0, cos(bend)}});
    }
    at = world_of(PARENTS, stands, JOINTS);
    for (int i = 0; i < 4; i++) {
        Vec moved = vec_minus(at[upper[i] + 2].at, at[upper[i] + 1].at);
        CHECK(i < 2 ? moved.v[1] < -1 : moved.v[1] > 1);
        CHECK(fabs(moved.v[0]) < 1e-6);
    }
}

static void a_figure_may_bring_its_own_stance(void)
{
    Figure figure = made_figure();
    Place *stance = mem(JOINTS, sizeof *stance);
    for (int j = 0; j < JOINTS; j++) {
        stance[j] = (Place){WAYS[j], NO_TURN};
    }
    stance[3].turn = (Quat){{0, -sqrt(0.5), 0, sqrt(0.5)}}; /* the left arm out to the side */
    figure.stance = stance;
    Pack pack = written(&figure);
    const Place *at = standing(&pack);
    CHECK(vec_apart(at[5].at, (Vec){{0.76, 1.5, 0}}) < 1e-6 && vec_apart(at[8].at, (Vec){{-0.18, 0.92, 0}}) < 1e-6);
}

static const char AUTHORED[] = "\"arms\":\"authored\",\"authored\":{\"grip\":[0.08,-0.55,0.76],\"foregrip\":[0,0.03,0.45],"
                               "\"bends\":[[-0.2,-1,-0.6],[0.2,-1,-0.6]],\"blade\":18}";

/* Times the clips of the figure and puts a weapon into its hands, with the arms that a hold names. */
static void arm_pack(Pack *pack, const char *timing, const char *arms)
{
    const char *spec = text("{\"schema\":\"modinstaller.clip-patch/1\",\"timing\":[%s],\"adjust\":[],\"hold\":{\"keep\":[],\"carried\":\"hand\","
                            "\"left\":\"barrel\",\"fingers\":[[0.2,-0.1,1],[-1,0.2,0.4]],%s},\"clips\":[{\"name\":\"run\","
                            "\"over\":\"idle_breath\",\"frames\":1,\"plant\":[],\"joints\":{}}]}",
                            timing, arms);
    const char *clips = "data/demo/made/clips.bin";
    Overlay overlay = {.file = "made", .to = clips, .base = clips, .data = bytes_text(spec),
                       .row = JSON_NEW({"overlay", json_text("overlays/demo/hold")})};
    clip_patch_apply(pack, &overlay);
}

/* A pack with the figure as every real one gets it: with an overlay that puts a weapon into its hands. */
static Pack armed_pack(void)
{
    Figure figure = made_figure();
    Pack pack = written(&figure);
    arm_pack(&pack, "", AUTHORED);
    return pack;
}

/* The made figure as its game would draw it armed: the left arm reaches far ahead. */
static Pack ready_pack(void)
{
    Figure figure = made_figure();
    Place *idle = figure.clips[0].frames.items[0];
    idle[3].turn = (Quat){{-sin(0.45), 0, 0, cos(0.45)}};
    idle[4].turn = (Quat){{-sin(0.25), 0, 0, cos(0.25)}};
    return written(&figure);
}

static const AuditRules RULES = {.reach = 0.8, .elbow = 30, .story = {75, true}, .match = {75, true}};

static void a_hold_with_the_arms_of_the_source_keeps_them(void)
{
    Pack pack = ready_pack();
    const AuditFigures source = audit_figures(&pack);
    arm_pack(&pack, "", "\"arms\":\"source\"");
    const AuditFigures held = audit_figures(&pack);
    CHECK(source.count == 1 && held.count == 1 && held.items[0].clip_count == 2);
    for (int side = 0; side < 2; side++) {
        CHECK(held.items[0].reach[side] > 0.85 * source.items[0].reach[side]);
        CHECK(vec_dot(held.items[0].elbows[side], source.items[0].elbows[side]) > 0.9);
    }
    audit_check(&pack, &source, &RULES);
    REFUSED("made lacks the clip portrait, which the game asks", audit_moves(&pack));
    CHECK(json_get(audit_report(&pack, &source), "fighters")->count == 1);
}

/* A game ends a loop on the pose it starts with. Kept as a frame, it stops the feet for a moment in each stride. */
static void a_loop_that_ends_on_its_first_pose_is_refused(void)
{
    enum { STEPS = 4 };
    for (int last = STEPS - 1; last <= STEPS; last++) {
        Figure figure = made_figure();
        const Place *idle = figure.clips[0].frames.items[0];
        FigureClip *clips = mem(2, sizeof *clips);
        clips[0] = figure.clips[0];
        clips[1] = (FigureClip){.name = "strafe_left"};
        for (int i = 0; i <= STEPS; i++) {
            Place *pose = mem(JOINTS, sizeof *pose);
            memcpy(pose, idle, JOINTS * sizeof *pose);
            double angle = 0.4 * sin(2 * M_PI * i / STEPS + 0.5);
            pose[9].turn = (Quat){{sin(angle / 2), 0, 0, cos(angle / 2)}};
            pose[12].turn = (Quat){{-sin(angle / 2), 0, 0, cos(angle / 2)}};
            PUSH(&clips[1].frames, pose);
        }
        figure.clips = clips;
        figure.clip_count = 2;
        Pack pack = written(&figure);
        const char *timing = text("{\"clip\":\"strafe_left\",\"trim\":[0,%d],\"speed\":0.5,\"close\":0}", last);
        if (last == STEPS) {
            REFUSED("repeats the first", arm_pack(&pack, timing, AUTHORED));
            continue;
        }
        arm_pack(&pack, timing, AUTHORED);
        const Json *listing = pack_json(&pack, "data/demo/made/clips.json"), *rows = json_get(listing, "clips");
        CHECK(json_get_int(rows->items[1], "frames") == 2 * STEPS);
    }
}

/* The defect that made arms look tiny: right bones, folded until the hand lies beside the elbow. The grip is a good one and the
 * foregrip lies at the left shoulder, so the audit alone can see it. */
static void a_hold_that_folds_an_arm_is_refused(void)
{
    Pack pack = ready_pack();
    const AuditFigures source = audit_figures(&pack);
    arm_pack(&pack, "", "\"arms\":\"authored\",\"authored\":{\"grip\":[0,-0.6,0.62],\"foregrip\":[0.6,0.5,-0.5],"
                    "\"bends\":[[-0.2,-1,-0.6],[0.2,-1,-0.6]],\"blade\":0}");
    REFUSED("folds the", audit_check(&pack, &source, &(AuditRules){.reach = 0.8}));
}

static void an_arm_of_another_length_or_clip_is_refused(void)
{
    Pack pack = ready_pack();
    AuditFigures source = audit_figures(&pack);
    audit_check(&pack, &source, &RULES);
    source.items[0].bones[1][1] *= 1.05;
    REFUSED("the left forearm has 0.952 of the length", audit_check(&pack, &source, &RULES));
    source.items[0].bones[1][1] /= 1.05;
    source.items[0].elbows[0] = vec_scaled(source.items[0].elbows[0], -1);
    REFUSED("the right elbow points 180 degrees away", audit_check(&pack, &source, &RULES));
    source.items[0].elbows[0] = vec_scaled(source.items[0].elbows[0], -1);
    source.items[0].clips[0].source++;
    REFUSED("idle_breath plays the clip", audit_check(&pack, &source, &RULES));
}

static void authored_arms_stand_with_their_numbers_alone(void)
{
    Pack pack = ready_pack();
    REFUSED("only then", arm_pack(&pack, "", "\"arms\":\"authored\""));
    REFUSED("only then", arm_pack(&pack, "", text("\"arms\":\"source\",%s", strstr(AUTHORED, "\"authored\":{"))));
}

/* Adds a square of one colour, which a joint carries, by its left, its bottom and its size in the units of the source. */
static void add_square(Figure *figure, int joint, const double from[static 2], const double size[static 2], double front,
                       const uint8_t colour[static 3])
{
    Batch batch = {.skin = {.texture = NO_TEXTURE}, .colour = {colour[0], colour[1], colour[2], 255}, .corners = mem(4, sizeof(Corner)),
                   .corner_count = 4};
    for (int k = 0; k < 4; k++) {
        double x = from[0] + (k == 1 || k == 2 ? size[0] : 0), z = from[1] + (k > 1 ? size[1] : 0);
        batch.corners[k] = (Corner){.joint = joint, .position = {{x, -front, z}}, .normal = {{0, -1, 0}}};
    }
    PUSH(&batch.faces, ((Face){{0, 1, 2}}));
    PUSH(&batch.faces, ((Face){{0, 2, 3}}));
    PUSH(&figure->batches, batch);
}

/* The portrait of a red face of 20 by 25 with a blue nose, a green crown over it, blue feathers at one side and a white arm before it.
 * still is its pose, or NULL for that of the idle clip. */
static Picture made_portrait(const Framing *framing, Place *still)
{
    Figure figure = made_figure();
    figure.still = still;
    figure.batches = (Batches){0};
    figure.face = framing;
    add_square(&figure, 2, (double[]){-2, 10}, (double[]){4, 4}, 12, (uint8_t[]){0, 0, 200});
    add_square(&figure, 2, (double[]){-10, 0}, (double[]){20, 25}, 5, (uint8_t[]){200, 0, 0});
    add_square(&figure, 2, (double[]){-10, 25}, (double[]){20, 35}, 5, (uint8_t[]){0, 200, 0});
    add_square(&figure, 2, (double[]){10, 40}, (double[]){40, 5}, 0, (uint8_t[]){0, 0, 200});
    for (int joint = 0; joint < JOINTS; joint++) {
        if (joint != 2) {
            add_square(&figure, joint, (double[]){-1, -1}, (double[]){2, 2}, 0, (uint8_t[]){90, 90, 90});
        }
    }
    add_square(&figure, 3, (double[]){-60, 0}, (double[]){80, 120}, 40, (uint8_t[]){250, 250, 250});
    Pack pack = written(&figure);
    return png_read(pack_bytes(&pack, "images/demo/made.png"));
}

enum { PORTRAIT = 180 };

/* Where a portrait shows a colour, 0 for red to 2 for blue. A line counts as much as its most solid pixel of the colour, so a pixel at
 * the edge of a part, which the part only touches, adds what it covers and not a whole line. */
typedef struct {
    double share[2], middle[2]; /* the columns and the rows that hold it, and their mean, in shares of the picture */
} Spot;

static Spot spot_of(const Picture *picture, int colour)
{
    CHECK(picture->width == PORTRAIT && picture->height == PORTRAIT);
    Spot out = {0};
    for (size_t way = 0; way < 2; way++) {
        double lines = 0, sum = 0;
        for (size_t a = 0; a < PORTRAIT; a++) {
            uint8_t solid = 0;
            for (size_t b = 0; b < PORTRAIT; b++) {
                const uint8_t *pixel = picture->rgba + 4 * (way ? a * PORTRAIT + b : b * PORTRAIT + a);
                if (pixel[colour] > 100 && !pixel[(colour + 1) % 3] && !pixel[(colour + 2) % 3] && pixel[3] > solid) {
                    solid = pixel[3];
                }
            }
            lines += solid / 255.0;
            sum += solid / 255.0 * (double)a;
        }
        out.share[way] = lines / PORTRAIT;
        out.middle[way] = lines > 0 ? (sum / lines + 0.5) / PORTRAIT : 0;
    }
    return out;
}

static void a_face_has_room_in_its_portrait_under_a_crown_and_behind_an_arm(void)
{
    const Picture plain = made_portrait(nullptr, nullptr), wide = made_portrait(&(Framing){.zoom = 0.5}, nullptr);
    const Spot face = spot_of(&plain, 0), crown = spot_of(&plain, 1), far = spot_of(&wide, 0);
    CHECK(fabs(face.share[0] - 0.64) < 0.05 && fabs(face.share[1] - 0.8) < 0.05);
    CHECK(fabs(face.middle[0] - 0.5) < 0.03 && fabs(face.middle[1] - 0.46) < 0.04);
    CHECK(crown.share[1] < 0.1);
    CHECK(fabs(far.share[0] - 0.32) < 0.05);
}

static void a_face_looks_where_its_framing_turns_it(void)
{
    const Picture plain = made_portrait(nullptr, nullptr), right = made_portrait(&(Framing){.zoom = 1, .yaw = 30}, nullptr);
    const Picture left = made_portrait(&(Framing){.zoom = 1, .yaw = -30}, nullptr), down = made_portrait(&(Framing){.zoom = 1, .pitch = 20}, nullptr);
    const Spot front = spot_of(&plain, 2);
    CHECK(fabs(front.middle[0] - 0.5) < 0.03);
    CHECK(spot_of(&right, 2).middle[0] > 0.55 && spot_of(&left, 2).middle[0] < 0.45);
    CHECK(spot_of(&down, 2).middle[1] > front.middle[1] + 0.03);
}

/* A red face with a blue braid behind it that reaches far below the chin. */
static Pack braided_pack(bool braid, bool loose)
{
    Figure figure = made_figure();
    add_square(&figure, 2, (double[]){-10, 0}, (double[]){20, 25}, 5, (uint8_t[]){200, 0, 0});
    if (braid) {
        add_square(&figure, 2, (double[]){-8, -60}, (double[]){16, 80}, -5, (uint8_t[]){0, 0, 200});
        const Batch *hair = &figure.batches.items[figure.batches.count - 1];
        for (size_t i = 0; i < hair->corner_count; i++) {
            hair->corners[i].loose = loose;
        }
    }
    return written(&figure);
}

static Vec head_tag(Pack *pack)
{
    const Json *tag = json_get(pack_json(pack, "data/demo/made/rig.json"), "tags")->items[2];
    CHECK(!strcmp(json_get_text(tag, "tag"), "tag_head"));
    Vec out;
    json_numbers(json_get(tag, "position"), out.v, 3);
    return out;
}

static void a_braid_moves_neither_the_portrait_nor_the_middle_of_the_head(void)
{
    Pack plain = braided_pack(false, false), loose = braided_pack(true, true), stiff = braided_pack(true, false);
    const Picture shown[] = {png_read(pack_bytes(&plain, "images/demo/made.png")), png_read(pack_bytes(&loose, "images/demo/made.png")),
                             png_read(pack_bytes(&stiff, "images/demo/made.png"))};
    const Spot face = spot_of(&shown[0], 0), same = spot_of(&shown[1], 0), moved = spot_of(&shown[2], 0);
    CHECK(fabs(face.middle[1] - same.middle[1]) < 1e-9 && fabs(face.share[1] - same.share[1]) < 1e-9 && spot_of(&shown[1], 2).share[1] > 0);
    CHECK(fabs(face.middle[1] - moved.middle[1]) > 0.1);
    CHECK(vec_apart(head_tag(&plain), head_tag(&loose)) < 1e-9 && vec_apart(head_tag(&plain), head_tag(&stiff)) > 0.1);
}

/* The head of the still looks aside, so the nose does too, while the figure itself idles. */
static void a_portrait_has_a_pose_of_its_own(void)
{
    const Figure figure = made_figure();
    const Framing face = {.zoom = 1, .clip = 7}, late = {.zoom = 1, .clip = 7, .frame = 1};
    Place *still = still_of("made", &face, &figure.clips[0].frames, JOINTS);
    const Picture plain = made_portrait(&face, nullptr), same = made_portrait(&face, still);
    CHECK(!memcmp(plain.rgba, same.rgba, 4 * PORTRAIT * PORTRAIT));
    still[2].turn = (Quat){{0, 0, sin(0.3), cos(0.3)}};
    const Picture aside = made_portrait(&face, still);
    CHECK(fabs(spot_of(&aside, 2).middle[0] - spot_of(&plain, 2).middle[0]) > 0.05);
    REFUSED("the clip 7 has 1 frames, and the portrait takes the frame 1", (void)still_of("made", &late, &figure.clips[0].frames, JOINTS));
}

/* A second look keeps the pictures it shares under their numbers and gives the others numbers of its own. */
static void a_look_has_its_own_pictures_model_and_portrait(void)
{
    static uint8_t red[4] = {200, 0, 0, 255}, blue[4] = {0, 0, 200, 255}, grey[4] = {90, 90, 90, 255};
    static uint8_t *reds[1] = {red}, *blues[1] = {blue}, *greys[1] = {grey};
    static const FigureTexture textures[] = {{3, {1, 1, reds, 1, 1}}, {5, {1, 1, greys, 1, 1}}};
    static const Texture worn[] = {{1, 1, blues, 1, 1}, {1, 1, greys, 1, 1}};
    Figure figure = made_figure();
    figure.textures = textures;
    figure.texture_count = 2;
    for (size_t i = 0; i < figure.batches.count; i++) {
        figure.batches.items[i].skin.texture = i == 2 ? 3 : 5;
    }
    Costume looks[2] = {costume_of(&figure, "blue", "Blue", worn, 1), costume_of(&figure, "plain", "Plain", worn, 2)};
    CHECK(looks[0].textures[0].number == 5 && looks[0].textures[1].number == 10003 && looks[1].textures[1].number == 20003);
    CHECK(figure.batches.items[2].skin.texture == 3 && looks[0].batches.items[2].skin.texture == 10003);
    CHECK(looks[0].batches.items[0].corners != figure.batches.items[0].corners);
    figure.costumes = looks;
    figure.costume_count = 2;
    Pack pack = written(&figure);
    const Json *file = pack_json(&pack, "data/demo/made/skins.json"), *rows = json_get(file, "skins");
    schema_check(file, schema_load("motech.skins/1"), "skins.json");
    CHECK(rows->count == 2 && !strcmp(json_get_text(rows->items[0], "id"), "blue") && !strcmp(json_get_text(rows->items[1], "title"), "Plain"));
    CHECK(!strcmp(json_get_text(rows->items[0], "model"), "models/demo/made_blue.glb") && pack_find(&pack, "models/demo/made_blue.glb"));
    const Picture first = png_read(pack_bytes(&pack, "images/demo/made.png"));
    const Picture second = png_read(pack_bytes(&pack, json_get_text(rows->items[0], "portrait")));
    CHECK(memcmp(first.rgba, second.rgba, 4 * PORTRAIT * PORTRAIT) != 0);
    looks[1].id = "blue";
    REFUSED("made has two looks named blue", (void)written(&figure));
}

/* A texture of a dark and a light texel gives every tone between the two, so no texel shows as a block. */
static void a_portrait_is_smooth_between_texels(void)
{
    static uint8_t pixels[2 * 4] = {40, 40, 40, 255, 200, 200, 200, 255};
    static uint8_t *frames[1] = {pixels};
    static const FigureTexture texture = {3, {2, 1, frames, 1, 1}};
    static const double corners[4][2] = {{0.5, 0.5}, {1.5, 0.5}, {1.5, 0.5}, {0.5, 0.5}};
    Figure figure = made_figure();
    figure.batches = (Batches){0};
    figure.textures = &texture;
    figure.texture_count = 1;
    for (int joint = 0; joint < JOINTS; joint++) {
        add_square(&figure, joint, (double[]){-10, 0}, (double[]){20, 20}, joint == 2 ? 5 : 0, (uint8_t[]){0, 0, 0});
    }
    figure.batches.items[2].skin.texture = 3;
    for (int k = 0; k < 4; k++) {
        memcpy(figure.batches.items[2].corners[k].uv, corners[k], sizeof corners[k]);
    }
    Pack pack = written(&figure);
    const Picture out = png_read(pack_bytes(&pack, "images/demo/made.png"));
    size_t tones = 0;
    for (size_t x = PORTRAIT / 4; x < 3 * PORTRAIT / 4; x++) { /* the face reaches past both ends of this */
        const uint8_t *left = out.rgba + 4 * (PORTRAIT * PORTRAIT / 2 + x - 1), *right = left + 4;
        CHECK(right[0] >= left[0] && right[0] - left[0] < 8);
        tones += right[0] > left[0];
    }
    CHECK(tones > 80);
}

/* A pack with one pickup of each kind that a game may have. */
static Pack found_pack(double spin, const char *missing, const char *id)
{
    static Source source;
    source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Json *rows = json_list();
    json_push(rows, JSON_NEW({"overlay", json_text("overlays/demo/made")}));
    const char *pickups = text("{\"schema\":\"monkeywars.pickup/1\",\"pack\":\"demo\",\"pickups\":[{\"id\":\"%s\",\"role\":\"weapon\",\"base\":{"
                               "\"model\":\"models/demo/bow.glb\",\"animation\":{\"spin\":%g,\"bob_height\":0,\"bob_seconds\":0,\"scale\":1,"
                               "\"pulse\":0,\"pulse_seconds\":0}}}]}",
                               id, spin);
    const char *cues = text("{\"schema\":\"motech.cues/1\",\"pack\":\"demo\",\"cues\":[],\"owners\":[{\"owner\":{\"kind\":\"pickup\","
                            "\"id\":\"%s\"},\"missing\":[%s]}]}",
                            id, missing);
    pack_add(&pack, "data/demo/pickups.json", bytes_text(pickups), rows);
    pack_add(&pack, "data/demo/cues.json", bytes_text(cues), json_copy(rows));
    return pack;
}

static void a_pickup_turns_and_sounds_as_in_its_game(void)
{
    const AuditFigures none = {0};
    static const AuditRules still = {.story = {0, false}, .match = {75, true}, .turning = "life_force"};
    Pack good = found_pack(75, "", "weapon_bow"), stiff = found_pack(0, "", "weapon_bow");
    Pack mute = found_pack(75, "\"pickup\"", "weapon_bow"), gone = found_pack(75, "\"respawn\"", "weapon_bow");
    audit_check(&good, &none, &RULES);
    REFUSED("does not turn or sound", audit_check(&stiff, &none, &RULES));
    REFUSED("does not turn or sound", audit_check(&mute, &none, &RULES));
    REFUSED("does not turn or sound", audit_check(&gone, &none, &RULES));
    Pack story = found_pack(0, "\"respawn\"", "weapon_bow"), force = found_pack(75, "\"respawn\"", "life_force_1");
    audit_check(&story, &none, &still);
    audit_check(&force, &none, &still);
    audit_check(&good, &none, &still); /* of a match alone */
    REFUSED("does not turn or sound", audit_check(&gone, &none, &still));
}

static void a_weapon_in_its_hands_leaves_a_figure_its_straight_stance(void)
{
    Pack pack = armed_pack();
    const Place *at = standing(&pack);
    CHECK(vec_apart(at[5].at, (Vec){{0.18, 0.92, 0}}) < 1e-6 && vec_apart(at[8].at, (Vec){{-0.18, 0.92, 0}}) < 1e-6);
    CHECK(vec_apart(at[11].at, (Vec){{0.1, 0.08, 0}}) < 1e-6 && vec_apart(at[14].at, (Vec){{-0.1, 0.08, 0}}) < 1e-6);
}

/* MonkeyWars refuses a fighter, a boss too, whose forearm leaves the plane that its elbow bends in as the rig stands. Its elbow
 * takes a cosine of 0.8 and more between the upper arm and the forearm sideways of that plane. */
static void a_weapon_in_its_hands_leaves_each_forearm_within_the_bend_of_its_elbow(void)
{
    Pack pack = armed_pack();
    const Place *at = standing(&pack);
    for (int upper = 3; upper <= 6; upper += 3) {
        Vec above = vec_minus(at[upper + 1].at, at[upper].at), below = vec_minus(at[upper + 2].at, at[upper + 1].at);
        CHECK(vec_dot(above, below) >= 0.8 * vec_length(above) * vec_length(below));
    }
}

/* Each joint of the made figure has a vertex right on it, which has to stay there when the model is bound to the held pose. */
static void a_weapon_in_its_hands_keeps_the_skin_on_its_bones(void)
{
    Pack pack = armed_pack();
    Bytes held;
    const Json *model = glb_parts(pack_bytes(&pack, "models/demo/made.glb"), &held), *nodes = json_get(model, "nodes");
    Place *local = mem(JOINTS, sizeof *local);
    double nearest[JOINTS];
    for (size_t i = 0; i < JOINTS; i++) {
        json_numbers(json_get(nodes->items[i], "translation"), local[i].at.v, 3);
        json_numbers(json_get(nodes->items[i], "rotation"), local[i].turn.v, 4);
        nearest[i] = INFINITY;
    }
    const Place *bound = world_of(PARENTS, local, JOINTS);
    CHECK(vec_apart(bound[8].at, standing(&pack)[8].at) > 0.1); /* the hand holds the weapon there and does not hang */
    const Json *primitives = json_get(json_get(model, "meshes")->items[0], "primitives");
    for (size_t p = 0; p < primitives->count; p++) {
        const Json *attributes = json_get(primitives->items[p], "attributes");
        Doubles at = glb_numbers(model, held, json_get_int(attributes, "POSITION"), nullptr);
        Doubles joints = glb_numbers(model, held, json_get_int(attributes, "JOINTS_0"), nullptr);
        for (size_t v = 0; v < at.count / 3; v++) {
            size_t joint = (size_t)joints.items[4 * v];
            nearest[joint] = fmin(nearest[joint], vec_apart((Vec){{at.items[3 * v], at.items[3 * v + 1], at.items[3 * v + 2]}}, bound[joint].at));
        }
    }
    for (size_t i = 0; i < JOINTS; i++) {
        CHECK(nearest[i] < 1e-4);
    }
}

static void a_figure_that_faces_the_back_is_turned_around(void)
{
    Figure figure = made_figure();
    figure.faces_back = true;
    Pack pack = written(&figure);
    const Place *at = standing(&pack);
    CHECK(vec_apart(at[5].at, (Vec){{-0.18, 0.92, 0}}) < 1e-6 && at[2].at.v[1] > at[1].at.v[1]);
    Vec front = quat_rotate(at[0].turn, (Vec){{0, 0, 1}});
    CHECK(vec_apart(front, (Vec){{0, 0, -1}}) < 1e-6);
}

/* The made figure with a second clip, a fall in which each joint has other turns than in idle. */
static Figure falling_figure(void)
{
    Figure figure = made_figure();
    FigureClip *clips = mem(2, sizeof *clips);
    clips[0] = figure.clips[0];
    clips[1] = (FigureClip){.name = "death"};
    for (int f = 0; f < 3; f++) {
        Place *pose = mem(JOINTS, sizeof *pose);
        memcpy(pose, clips[0].frames.items[0], JOINTS * sizeof *pose);
        pose[0].at.v[2] = 100 - 40 * f;
        pose[4].turn = (Quat){{sin(0.2 * f), 0, 0, cos(0.2 * f)}};
        PUSH(&clips[1].frames, pose);
    }
    figure.clips = clips;
    figure.clip_count = 2;
    return figure;
}

/* A fall made on a body with half the left upper arm and half the way up to the chest, as one of the first game is. */
static void a_clip_of_another_body_takes_the_bones_of_its_figure(void)
{
    Figure figure = falling_figure();
    Poses *fall = &figure.clips[1].frames;
    for (size_t f = 0; f < fall->count; f++) {
        fall->items[f][4].at = vec_scaled(WAYS[4], 0.57);
        fall->items[f][1].at = vec_scaled(WAYS[1], 0.48);
    }
    REFUSED("forearm_l has 0.570 of its length in death", limbs_check_arms(&figure));
    limbs_keep_bones("death", fall, figure.clips[0].frames.items[0], PARENTS, JOINTS);
    limbs_check_arms(&figure);
    for (size_t f = 0; f < fall->count; f++) {
        for (int j = 1; j < JOINTS; j++) {
            CHECK(vec_apart(fall->items[f][j].at, WAYS[j]) < 1e-9);
        }
        CHECK(fall->items[f][0].at.v[2] == 100 - 40 * (double)f); /* the body still falls */
        CHECK(fabs(fall->items[f][4].turn.v[0] - sin(0.2 * (double)f)) < 1e-9);
    }
}

static void a_clip_that_moves_a_joint_along_its_parent_is_refused(void)
{
    Figure figure = falling_figure();
    figure.clips[1].frames.items[2][8].at.v[2] -= 1;
    REFUSED("the clip death moves the joint 8", limbs_keep_bones("death", &figure.clips[1].frames, figure.clips[0].frames.items[0], PARENTS, JOINTS));
}

static void both_arms_of_a_figure_are_as_long(void)
{
    static const int ends[] = {4, 5, 7, 8};
    for (size_t e = 0; e < COUNT(ends); e++) {
        Figure figure = falling_figure();
        limbs_check_arms(&figure);
        for (size_t i = 0; i < figure.clip_count; i++) {
            for (size_t f = 0; f < figure.clips[i].frames.count; f++) {
                Place *place = &figure.clips[i].frames.items[f][ends[e]];
                place->at = vec_scaled(place->at, 0.8);
            }
        }
        REFUSED("of the right side", limbs_check_arms(&figure));
    }
}

static void a_stray_pivot_is_no_end_of_a_bone(void)
{
    Figure figure = falling_figure();
    for (size_t i = 0; i < figure.clip_count; i++) {
        for (size_t f = 0; f < figure.clips[i].frames.count; f++) {
            figure.clips[i].frames.items[f][8].at.v[2] = -3;
        }
    }
    REFUSED("of the right side", limbs_check_arms(&figure));
    figure.stray = "hand_r";
    limbs_check_arms(&figure);
}

TestList skin_tests(void)
{
    static const Test tests[] = {
        {"every_bone_names_its_joint_and_holds_no_limit", every_bone_names_its_joint_and_holds_no_limit},
        {"a_rig_stands_straight_and_not_as_it_idles", a_rig_stands_straight_and_not_as_it_idles},
        {"bent_and_rolled_limbs_come_to_hang_straight", bent_and_rolled_limbs_come_to_hang_straight},
        {"a_figure_may_bring_its_own_stance", a_figure_may_bring_its_own_stance},
        {"a_weapon_in_its_hands_leaves_a_figure_its_straight_stance", a_weapon_in_its_hands_leaves_a_figure_its_straight_stance},
        {"a_weapon_in_its_hands_leaves_each_forearm_within_the_bend_of_its_elbow",
         a_weapon_in_its_hands_leaves_each_forearm_within_the_bend_of_its_elbow},
        {"a_weapon_in_its_hands_keeps_the_skin_on_its_bones", a_weapon_in_its_hands_keeps_the_skin_on_its_bones},
        {"a_figure_that_faces_the_back_is_turned_around", a_figure_that_faces_the_back_is_turned_around},
        {"a_clip_of_another_body_takes_the_bones_of_its_figure", a_clip_of_another_body_takes_the_bones_of_its_figure},
        {"a_clip_that_moves_a_joint_along_its_parent_is_refused", a_clip_that_moves_a_joint_along_its_parent_is_refused},
        {"both_arms_of_a_figure_are_as_long", both_arms_of_a_figure_are_as_long},
        {"a_stray_pivot_is_no_end_of_a_bone", a_stray_pivot_is_no_end_of_a_bone},
        {"a_hold_with_the_arms_of_the_source_keeps_them", a_hold_with_the_arms_of_the_source_keeps_them},
        {"a_loop_that_ends_on_its_first_pose_is_refused", a_loop_that_ends_on_its_first_pose_is_refused},
        {"a_hold_that_folds_an_arm_is_refused", a_hold_that_folds_an_arm_is_refused},
        {"an_arm_of_another_length_or_clip_is_refused", an_arm_of_another_length_or_clip_is_refused},
        {"authored_arms_stand_with_their_numbers_alone", authored_arms_stand_with_their_numbers_alone},
        {"a_face_has_room_in_its_portrait_under_a_crown_and_behind_an_arm",
         a_face_has_room_in_its_portrait_under_a_crown_and_behind_an_arm},
        {"a_portrait_has_a_pose_of_its_own", a_portrait_has_a_pose_of_its_own},
        {"a_braid_moves_neither_the_portrait_nor_the_middle_of_the_head", a_braid_moves_neither_the_portrait_nor_the_middle_of_the_head},
        {"a_look_has_its_own_pictures_model_and_portrait", a_look_has_its_own_pictures_model_and_portrait},
        {"a_portrait_is_smooth_between_texels", a_portrait_is_smooth_between_texels},
        {"a_face_looks_where_its_framing_turns_it", a_face_looks_where_its_framing_turns_it},
        {"a_pickup_turns_and_sounds_as_in_its_game", a_pickup_turns_and_sounds_as_in_its_game},
    };
    return (TestList){tests, COUNT(tests)};
}
