/* The fighters of the second game. Every figure and record is made in code. */
#include <math.h>

#include "core/assets.h"
#include "games/turok2/turok2.h"
#include "test.h"

enum { JOINTS = 24 };

static Bytes made_player(unsigned type, unsigned number, unsigned variant, int picture)
{
    uint8_t *out = mem(64, 1);
    out[3] = (uint8_t)type;
    out[13] = (uint8_t)number;
    out[14] = (uint8_t)variant;
    out[18] = (uint8_t)picture;
    return (Bytes){out, 64};
}

static void an_actor_names_the_variant_and_the_picture_of_its_player(void)
{
    PlayerLook gant = turok2_player(made_player(ACTOR_PLAYER, 2, 9, RUNS_THROUGH), 2);
    PlayerLook iggy = turok2_player(made_player(ACTOR_PLAYER, 7, 6, 7), 7);
    CHECK(gant.variant == 9 && gant.picture == RUNS_THROUGH && iggy.variant == 6 && iggy.picture == 7);
    REFUSED("not the player 3", (void)turok2_player(made_player(ACTOR_PLAYER, 2, 9, 0), 3));
    REFUSED("not the player 2", (void)turok2_player(made_player(ACTOR_PROP, 2, 9, 0), 2));
}

/* A figure of one triangle that hangs on a joint. Joint 13 lies one unit up, and joint 14 two units above it with a quarter turn. */
static Figure made_figure(int joint, bool inward)
{
    static int parents[JOINTS];
    static const char *names[JOINTS];
    Place *pose = mem(JOINTS, sizeof *pose);
    for (int i = 0; i < JOINTS; i++) {
        parents[i] = i - 1;
        names[i] = "joint";
        pose[i] = (Place){.turn = NO_TURN};
    }
    pose[13].at.v[2] = 1;
    pose[14] = (Place){{{0, 0, 2}}, {{0, 0, sqrt(0.5), sqrt(0.5)}}};
    Corner *corners = mem(3, sizeof *corners);
    static const double at[3][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    for (int i = 0; i < 3; i++) {
        corners[i] = (Corner){.joint = joint, .normal = {{0, 0, inward ? -100 : 100}}};
        memcpy(corners[i].position.v, at[i], sizeof at[i]);
    }
    Batch batch = {.skin = {.texture = NO_TEXTURE}, .corners = corners, .corner_count = 3};
    PUSH(&batch.faces, (Face){{0, 1, 2}});
    FigureClip *clips = mem(1, sizeof *clips);
    clips[0] = (FigureClip){.name = "idle_breath"};
    PUSH(&clips[0].frames, pose);
    Figure out = {.id = "made", .joints = names, .parents = parents, .joint_count = JOINTS, .clips = clips, .clip_count = 1};
    PUSH(&out.batches, batch);
    return out;
}

static Vec placed(const Figure *figure, size_t corner)
{
    const Corner *at = &figure->batches.items[0].corners[corner];
    Place joint = world_of(figure->parents, figure->clips[0].frames.items[0], JOINTS)[at->joint];
    return vec_add(joint.at, quat_rotate(joint.turn, at->position));
}

static void a_mesh_on_an_end_moves_to_the_joint_above_and_stays_in_its_place(void)
{
    Figure figure = made_figure(14, false);
    Vec before = placed(&figure, 1);
    turok2_fold_ends(&figure);
    CHECK(figure.batches.items[0].corners[1].joint == 13 && vec_apart(before, placed(&figure, 1)) < 1e-9);
    figure = made_figure(12, false);
    turok2_fold_ends(&figure);
    CHECK(figure.batches.items[0].corners[1].joint == 12);
}

static void an_end_that_bends_keeps_its_figure_out(void)
{
    Figure figure = made_figure(14, false);
    Place *bent = mem(JOINTS, sizeof *bent);
    memcpy(bent, figure.clips[0].frames.items[0], JOINTS * sizeof *bent);
    bent[14].turn = NO_TURN;
    PUSH(&figure.clips[0].frames, bent);
    REFUSED("bends in idle_breath", turok2_fold_ends(&figure));
    figure.batches.items[0].corners[0].joint = figure.batches.items[0].corners[1].joint = figure.batches.items[0].corners[2].joint = 12;
    turok2_fold_ends(&figure); /* an end that carries nothing may bend */
}

static void a_normal_that_points_into_the_body_turns_out(void)
{
    Figure inward = made_figure(12, true), outward = made_figure(12, false), along = made_figure(12, false);
    along.batches.items[0].corners[0].normal = (Vec){{100, 0, -10}}; /* along the face */
    turok2_face_out(&inward);
    turok2_face_out(&outward);
    turok2_face_out(&along);
    for (size_t i = 0; i < 3; i++) {
        CHECK(inward.batches.items[0].corners[i].normal.v[2] == 100 && outward.batches.items[0].corners[i].normal.v[2] == 100);
    }
    CHECK(along.batches.items[0].corners[0].normal.v[2] == -10);
}

/* Each fighter has its cues, and the clips that the cartridge lacks. */
static void every_fighter_of_the_select_screen_has_its_overlays(void)
{
    size_t count;
    const FighterRow *roster = turok2_roster(&count);
    const Json *files = json_get(asset_json("overlays/turok2/overlay.json"), "files");
    CHECK(count == 10 && !strcmp(roster[0].id, "turok") && !strcmp(roster[9].id, "telset"));
    for (size_t i = 0; i < count; i++) {
        size_t cues = 0, clips = 0;
        for (size_t k = 0; k < files->count; k++) {
            const char *file = json_get_text(files->items[k], "file"), *to = json_get_text(files->items[k], "to");
            cues += !strcmp(file, text("audio/%s.json", roster[i].id));
            clips += !strcmp(file, text("anims/%s.json", roster[i].id)) && !strcmp(to, text("data/turok2/%s/clips.bin", roster[i].id));
        }
        CHECK(cues == 1 && clips == 1);
        for (size_t k = 0; k < i; k++) {
            CHECK(strcmp(roster[i].id, roster[k].id) != 0 && strcmp(roster[i].title, roster[k].title) != 0);
        }
    }
}

TestList turok2_character_tests(void)
{
    static const Test tests[] = {
        {"an_actor_names_the_variant_and_the_picture_of_its_player", an_actor_names_the_variant_and_the_picture_of_its_player},
        {"a_mesh_on_an_end_moves_to_the_joint_above_and_stays_in_its_place", a_mesh_on_an_end_moves_to_the_joint_above_and_stays_in_its_place},
        {"an_end_that_bends_keeps_its_figure_out", an_end_that_bends_keeps_its_figure_out},
        {"a_normal_that_points_into_the_body_turns_out", a_normal_that_points_into_the_body_turns_out},
        {"every_fighter_of_the_select_screen_has_its_overlays", every_fighter_of_the_select_screen_has_its_overlays},
    };
    return (TestList){tests, COUNT(tests)};
}
