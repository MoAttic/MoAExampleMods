/* Where a fighter comes apart: the sheet that is made for a body of boxes, and each way in which a sheet does not fit one. */
#include <math.h>

#include "core/catalog.h"
#include "core/gibs.h"
#include "core/skin.h"
#include "test.h"

enum { JOINTS = 16, SIDES = 12, CORNERS = 8 };

static const char *const NAMES[JOINTS] = {"pelvis",      "chest",     "neck",   "head",    "upper_arm_l", "forearm_l", "hand_l", "upper_arm_r",
                                          "forearm_r",   "hand_r",    "thigh_l", "shin_l", "foot_l",      "thigh_r",   "shin_r", "foot_r"};
static const int PARENTS[JOINTS] = {-1, 0, 1, 2, 1, 4, 5, 1, 7, 8, 0, 10, 11, 0, 13, 14};
/* The way from the joint above, then the two ends and the half width of the box on the joint: centimetres, z up and facing -y. */
static const struct {
    Vec way;
    double from, to, half;
} BODY[JOINTS] = {{{{0, 0, 100}}, -8, 12, 12}, {{{0, 0, 20}}, -10, 32, 14}, {{{0, 0, 34}}, -4, 8, 5},  {{{0, 0, 8}}, -2, 20, 8},
                  {{{20, 0, 30}}, -30, 3, 5},  {{{0, 0, -30}}, -28, 2, 4},  {{{0, 0, -28}}, -16, 1, 4}, {{{-20, 0, 30}}, -30, 3, 5},
                  {{{0, 0, -30}}, -28, 2, 4},  {{{0, 0, -28}}, -16, 1, 4},  {{{9, 0, -5}}, -45, 4, 7},  {{{0, 0, -45}}, -42, 3, 6},
                  {{{0, 0, -42}}, -8, 2, 6},   {{{-9, 0, -5}}, -45, 4, 7},  {{{0, 0, -45}}, -42, 3, 6}, {{{0, 0, -42}}, -8, 2, 6}};

static Batch box_on(int joint)
{
    static const int faces[SIDES][3] = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4},
                                        {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
    Batch out = {.skin = {.texture = NO_TEXTURE}, .colour = {255, 255, 255, 255}, .corners = mem(CORNERS, sizeof(Corner)),
                 .corner_count = CORNERS};
    for (int c = 0; c < CORNERS; c++) {
        double half = BODY[joint].half;
        out.corners[c] = (Corner){.joint = joint, .normal = {{0, -1, 0}},
                                  .position = {{c & 1 ? half : -half, c & 2 ? half : -half, c & 4 ? BODY[joint].to : BODY[joint].from}}};
    }
    for (int f = 0; f < SIDES; f++) {
        PUSH(&out.faces, ((Face){{faces[f][0], faces[f][1], faces[f][2]}}));
    }
    return out;
}

/* A pack with one fighter of a box on each joint. One without its left arm has its joints all the same. wider is over 0 for a fighter with a
 * further look, whose thighs reach that many centimetres further to each side. */
static Pack boxed_pack(Cuts cuts, bool armless, double wider)
{
    static const Masses masses = {10, 20, 5, 2, 1, 0.5, 8, 4, 1};
    static const char *const upper[] = {"chest"}, *const lower[] = {"thigh_l"};
    static Source source;
    source = made_source();
    Figure figure = {.id = "boxes", .title = "Boxes", .metres = 0.01, .joints = NAMES, .parents = PARENTS, .joint_count = JOINTS,
                     .hand = "hand_r", .head = "head", .chest = "chest", .upper = upper, .upper_count = 1, .lower = lower,
                     .lower_count = 1, .bodies = human_bodies(&masses), .body_count = BODY_COUNT, .cuts = cuts};
    Place *idle = mem(JOINTS, sizeof *idle);
    for (int j = 0; j < JOINTS; j++) {
        idle[j] = (Place){BODY[j].way, NO_TURN};
        if (!armless || j < 4 || j > 6) {
            PUSH(&figure.batches, box_on(j));
        }
    }
    idle[8].turn = (Quat){{-sqrt(0.5), 0, 0, sqrt(0.5)}}; /* the sheet counts in the straight stance and not in the idle pose */
    figure.clips = mem(1, sizeof *figure.clips);
    figure.clip_count = 1;
    figure.clips[0] = (FigureClip){.name = "idle_breath"};
    PUSH(&figure.clips[0].frames, idle);
    Costume wide = {.id = "wide", .title = "Wide"};
    for (int j = 0; j < JOINTS; j++) {
        Batch box = box_on(j);
        for (int c = 0; c < CORNERS && (j == 10 || j == 13); c++) {
            box.corners[c].position.v[0] *= 1 + wider / BODY[j].half;
        }
        PUSH(&wide.batches, box);
    }
    figure.costumes = &wide;
    figure.costume_count = wider > 0;
    Pack pack = pack_new("demo", &source, "demo", "1");
    Json *rows = json_list();
    json_push(rows, JSON_NEW({"overlay", json_text("overlays/demo/boxes")}));
    Fighter fighter = figure_write(&pack, &figure, rows);
    catalog_add(&pack, "rompack", "Demo", &fighter, 1, &(Arenas){0});
    return pack;
}

static const char SHEET[] = "data/demo/boxes/gibs.json";

static Json *row_of(const Json *sheet, const char *part)
{
    const Json *parts = json_get(sheet, "parts");
    for (size_t i = 0; i < parts->count; i++) {
        if (!strcmp(json_get_text(parts->items[i], "part"), part)) {
            return parts->items[i];
        }
    }
    fail("the sheet has no %s", part);
}

static Vec numbers_of(const Json *row, const char *key)
{
    Vec out;
    json_numbers(json_get(row, key), out.v, 3);
    return out;
}

static bool names_exactly(const Json *row, const char *const *joints, size_t count) { return json_equal(json_get(row, "joints"), json_texts(joints, count)); }

static void a_sheet_cuts_five_parts_from_the_torso(void)
{
    Pack pack = boxed_pack(CUTS_FLESH, false, 0);
    const Json *sheet = pack_json(&pack, SHEET), *skin = json_get(sheet, "skin");
    CHECK(!strcmp(json_get_text(sheet, "schema"), "monkeywars.gibs/1") && json_get(sheet, "parts")->count == 6);
    CHECK(!strcmp(json_get_text(skin, "texture"), "textures/gibs/flesh.png") && !json_get(skin, "oil")->truth && !json_find(skin, "color"));
    const Json *head = row_of(sheet, "head"), *arm = row_of(sheet, "left_arm"), *other = row_of(sheet, "right_arm");
    const Json *leg = row_of(sheet, "right_leg"), *torso = row_of(sheet, "torso");
    CHECK(names_exactly(head, NAMES + 2, 2) && names_exactly(arm, NAMES + 4, 3) && names_exactly(other, NAMES + 7, 3));
    CHECK(names_exactly(leg, NAMES + 13, 3) && torso->count == 3);
    CHECK(numbers_of(head, "normal").v[1] > 0.5 && numbers_of(leg, "normal").v[1] < -0.5);
    CHECK(numbers_of(arm, "low").v[0] > 0.1 && numbers_of(other, "high").v[0] < -0.1); /* the left hand is at +x */
    CHECK(numbers_of(other, "low").v[1] < 0.8 && numbers_of(other, "high").v[2] < 0.2); /* the bent arm hangs in the stance */
    CHECK(numbers_of(arm, "point").v[1] > 1.2 && numbers_of(leg, "point").v[1] > 0.5);
    catalog_check(&pack);
}

static void a_machine_shows_metal_and_oil(void)
{
    Pack pack = boxed_pack(CUTS_METAL, false, 0);
    const Json *skin = json_get(pack_json(&pack, SHEET), "skin");
    CHECK(!strcmp(json_get_text(skin, "texture"), "textures/gibs/metal.png") && json_get(skin, "oil")->truth);
    CHECK(json_get(skin, "color")->count == 3);
}

static void a_figure_says_what_its_cuts_show(void)
{
    REFUSED("does not say what its cuts show", (void)boxed_pack(CUTS_UNNAMED, false, 0));
    Pack pack = boxed_pack(CUTS_NONE, false, 0);
    CHECK(!pack_find(&pack, SHEET));
    catalog_check(&pack);
}

static void a_body_that_no_plane_fits_is_refused(void)
{
    REFUSED("no plane cuts its left_arm from its torso", (void)boxed_pack(CUTS_FLESH, true, 0));
}

static void equal_bodies_get_equal_sheets(void)
{
    Pack one = boxed_pack(CUTS_FLESH, false, 0), other = boxed_pack(CUTS_FLESH, false, 0);
    CHECK(same_bytes(pack_bytes(&one, SHEET), pack_bytes(&other, SHEET)));
}

/* The bounds of a leg hold the wider thigh of a further look too, and both looks fit the one sheet. */
static void a_sheet_fits_every_look(void)
{
    Pack one = boxed_pack(CUTS_FLESH, false, 0), both = boxed_pack(CUTS_FLESH, false, 1.5);
    const double plain = numbers_of(row_of(pack_json(&one, SHEET), "left_leg"), "high").v[0];
    const double wide = numbers_of(row_of(pack_json(&both, SHEET), "left_leg"), "high").v[0];
    CHECK(pack_find(&both, "models/demo/boxes_wide.glb") && fabs(wide - plain - 0.015) < 1e-4);
    catalog_check(&both);
}

static Json *vec3(double x, double y, double z) { return json_floats((const double[]){x, y, z}, 3); }

static void a_sheet_that_does_not_fit_its_skin_is_refused(void)
{
    const struct {
        const char *part;
        const Json *fields; /* put in place of those of the part */
        const char *why;
    } breaks[] = {
        {"torso", JSON_NEW({"high", vec3(1, 1, 1)}), "torso has skin past its bounds"},
        {"torso", JSON_NEW({"normal", vec3(0, 1, 0)}), "the torso has bounds alone"},
        {"head", JSON_NEW({"high", vec3(1, 1, 1)}), "the bounds of head hold nothing"},
        {"head", JSON_NEW({"part", json_text("torso")}), "stands twice"},
        {"head", JSON_NEW({"point", vec3(0, 5, 0)}), "head has no skin of its joints beyond its cut"},
        {"left_arm", JSON_NEW({"normal", vec3(0, -0.5, 0)}), "is not of length 1"},
        {"left_arm", JSON_NEW({"joints", json_texts((const char *const[]){"tail"}, 1)}), "which the rig does not have"},
        {"left_arm", JSON_NEW({"joints", json_texts((const char *const[]){"hand_l", "neck"}, 2)}), "belongs to two parts"},
        {"left_arm", JSON_NEW({"low", vec3(0, 1, -1)}), "left_arm has skin past its bounds"},
        {"left_leg", JSON_NEW({"point", vec3(0, 0.3, 0)}, {"normal", vec3(0, -1, 0)}), "torso has skin past its bounds"},
        {"right_leg", JSON_NEW({"point", vec3(0, 5, 0)}, {"low", vec3(-9, -9, -9)}, {"high", vec3(9, 9, 9)}), "right_leg is cut where it has no skin"},
    };
    for (size_t i = 0; i < COUNT(breaks); i++) {
        Pack pack = boxed_pack(CUTS_FLESH, false, 0);
        const Json *sheet = pack_json(&pack, SHEET), *fields = breaks[i].fields;
        Json *row = row_of(sheet, breaks[i].part);
        for (size_t k = 0; k < fields->count; k++) {
            json_set(row, fields->keys[k], fields->items[k]);
        }
        pack_find(&pack, SHEET)->data = json_write(sheet, false);
        REFUSED(breaks[i].why, catalog_check(&pack));
    }
}

TestList gibs_tests(void)
{
    static const Test tests[] = {
        {"a_sheet_cuts_five_parts_from_the_torso", a_sheet_cuts_five_parts_from_the_torso},
        {"a_machine_shows_metal_and_oil", a_machine_shows_metal_and_oil},
        {"a_figure_says_what_its_cuts_show", a_figure_says_what_its_cuts_show},
        {"a_body_that_no_plane_fits_is_refused", a_body_that_no_plane_fits_is_refused},
        {"equal_bodies_get_equal_sheets", equal_bodies_get_equal_sheets},
        {"a_sheet_fits_every_look", a_sheet_fits_every_look},
        {"a_sheet_that_does_not_fit_its_skin_is_refused", a_sheet_that_does_not_fit_its_skin_is_refused},
    };
    return (TestList){tests, COUNT(tests)};
}
