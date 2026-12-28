/* The files of a figure: the ragdoll names the joint of a body between two bones, and the rig stands straight. */
#include <math.h>

#include "core/skin.h"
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
        {"a_figure_may_bring_its_own_stance", a_figure_may_bring_its_own_stance},
        {"a_figure_that_faces_the_back_is_turned_around", a_figure_that_faces_the_back_is_turned_around},
    };
    return (TestList){tests, COUNT(tests)};
}
