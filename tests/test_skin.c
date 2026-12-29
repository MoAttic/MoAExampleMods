/* The files of a figure: the ragdoll names the joint of a body between two bones, and the rig stands straight. */
#include <math.h>

#include "core/clip_patch.h"
#include "core/files.h"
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
                  .lower_count = 1, .bodies = human_bodies(&masses), .body_count = BODY_COUNT};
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

static Pack written(Figure *figure)
{
    static Source source;
    source = made_source();
    Pack pack = pack_new("demo", &source, "demo", "1");
    Json *rows = json_list();
    json_push(rows, JSON_NEW({"overlay", json_text("overlays/demo/made")}));
    (void)figure_write(&pack, figure, rows);
    return pack;
}

static void every_bone_names_its_joint_and_holds_no_limit(void)
{
    static const char *const wanted[JOINTS] = {"root", "spine", "neck", "shoulder", "elbow", "wrist", "hip", "knee", "ankle",
                                               "shoulder", "elbow", "wrist", "hip", "knee", "ankle"};
    Figure figure = made_figure();
    Pack pack = written(&figure);
    const Json *doll = pack_json(&pack, "data/demo/made/ragdoll.json"), *bones = json_get(doll, "joints");
    CHECK(!strcmp(json_get_text(doll, "schema"), "motech.ragdoll/3") && bones->count == JOINTS);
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
    CHECK(!strcmp(json_get_text(rig, "schema"), "motech.rig/2") && joints->count == JOINTS);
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

/* A pack with the figure as every real one gets it: with an overlay that puts a weapon into its hands. */
static Pack armed_pack(void)
{
    static const char spec[] =
        "{\"timing\":[],\"adjust\":[],\"hold\":{\"keep\":[],\"grip\":[-0.1,1.2,0.3],\"foregrip\":[0.05,1.2,0.5],\"bend\":[0,-1,0],"
        "\"fingers\":[[0,0,1],[0,0,1]],\"blade\":0,\"carried\":\"hand\"},"
        "\"clips\":[{\"name\":\"run\",\"over\":\"idle_breath\",\"frames\":1,\"plant\":[],\"joints\":{}}]}";
    Figure figure = made_figure();
    Pack pack = written(&figure);
    Json *characters = json_list(), *rows = json_list();
    json_push(characters, JSON_NEW({"id", json_text("made")}, {"moves", json_list()}));
    json_push(rows, JSON_NEW({"overlay", json_text("overlays/demo/made")}));
    pack_add(&pack, "data/demo/pack.json", json_write(JSON_NEW({"characters", characters}), false), rows);
    const char *clips = "data/demo/made/clips.bin";
    Overlay overlay = {.file = "made", .to = clips, .base = clips, .data = bytes_text(spec), .row = json_text("made")};
    clip_patch_apply(&pack, &overlay);
    return pack;
}

static void a_weapon_in_its_hands_leaves_a_figure_its_straight_stance(void)
{
    Pack pack = armed_pack();
    const Place *at = standing(&pack);
    CHECK(vec_apart(at[5].at, (Vec){{0.18, 0.92, 0}}) < 1e-6 && vec_apart(at[8].at, (Vec){{-0.18, 0.92, 0}}) < 1e-6);
    CHECK(vec_apart(at[11].at, (Vec){{0.1, 0.08, 0}}) < 1e-6 && vec_apart(at[14].at, (Vec){{-0.1, 0.08, 0}}) < 1e-6);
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

TestList skin_tests(void)
{
    static const Test tests[] = {
        {"every_bone_names_its_joint_and_holds_no_limit", every_bone_names_its_joint_and_holds_no_limit},
        {"a_rig_stands_straight_and_not_as_it_idles", a_rig_stands_straight_and_not_as_it_idles},
        {"bent_and_rolled_limbs_come_to_hang_straight", bent_and_rolled_limbs_come_to_hang_straight},
        {"a_figure_may_bring_its_own_stance", a_figure_may_bring_its_own_stance},
        {"a_weapon_in_its_hands_leaves_a_figure_its_straight_stance", a_weapon_in_its_hands_leaves_a_figure_its_straight_stance},
        {"a_weapon_in_its_hands_keeps_the_skin_on_its_bones", a_weapon_in_its_hands_keeps_the_skin_on_its_bones},
        {"a_figure_that_faces_the_back_is_turned_around", a_figure_that_faces_the_back_is_turned_around},
    };
    return (TestList){tests, COUNT(tests)};
}
