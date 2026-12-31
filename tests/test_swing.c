/* The fit of a body of the story on the joints of a fighter. The body and the fighter are made in code. */
#include "core/swing.h"

#include <math.h>

#include "test.h"

/* A body of 22 joints: the 17 of a fighter, a jaw with a tooth on the head, a tail, and a weapon with its muzzle in the right hand. */
enum { PELVIS, CHEST, HEAD, JAW, TOOTH, TAIL, LEG_R, LEG_L = LEG_R + 3, ARM_R = LEG_L + 3, ARM_L = ARM_R + 4, WEAPON = ARM_L + 4, MUZZLE, BODY_JOINTS };
static const char *const NAMES[] = {"pelvis",     "chest",       "head",      "thigh_r", "shin_r",     "foot_r",      "thigh_l",   "shin_l", "foot_l",
                                    "clavicle_r", "upper_arm_r", "forearm_r", "hand_r",  "clavicle_l", "upper_arm_l", "forearm_l", "hand_l"};
enum { NAMED = COUNT(NAMES) };
static const SwingRig RIG = {PELVIS, CHEST, HEAD, {{LEG_R, LEG_R + 1, LEG_R + 2}, {LEG_L, LEG_L + 1, LEG_L + 2}},
                             {{ARM_R, ARM_R + 1, ARM_R + 2, ARM_R + 3}, {ARM_L, ARM_L + 1, ARM_L + 2, ARM_L + 3}}, {WEAPON}, {9}, 0, 0};

typedef struct {
    int parents[BODY_JOINTS];
    Place pose[BODY_JOINTS], stands[NAMED];
    Corner corners[2][3 * BODY_JOINTS];
    Batch batches[2];
    Batches body;
} Made;

/* The body has legs of 100 units that bend back at the knee by ahead, and a fighter has straight legs of 60. */
static void make(Made *out, double ahead)
{
    *out = (Made){0};
    static const int parents[BODY_JOINTS] = {-1, PELVIS, CHEST, HEAD, JAW, PELVIS, PELVIS, LEG_R, LEG_R + 1, PELVIS, LEG_L, LEG_L + 1,
                                             CHEST, ARM_R, ARM_R + 1, ARM_R + 2, CHEST, ARM_L, ARM_L + 1, ARM_L + 2, ARM_R + 3, WEAPON};
    const double down = sqrt(2500 - ahead * ahead);
    const Vec ways[BODY_JOINTS] = {{{0, 0, 100}}, {{0, 0, 40}}, {{0, -20, 20}}, {{0, -5, -5}}, {{0, -5, 0}}, {{0, 20, 0}},
                                   {{-10, 0, 0}}, {{0, ahead, -down}}, {{0, -ahead, -down}}, {{10, 0, 0}}, {{0, ahead, -down}}, {{0, -ahead, -down}},
                                   {{-10, 0, 10}}, {{-5, 0, 0}}, {{0, 0, -20}}, {{0, 0, -20}}, {{10, 0, 10}}, {{5, 0, 0}}, {{0, 0, -20}}, {{0, 0, -20}},
                                   {{0, 0, -5}}, {{0, 0, -30}}};
    for (int i = 0; i < BODY_JOINTS; i++) {
        out->parents[i] = parents[i];
        out->pose[i] = (Place){ways[i], NO_TURN};
    }
    static const Vec stands[NAMED] = {{{0, 0, 60}}, {{0, 0, 80}}, {{0, 0, 110}}, {{-6, 0, 60}}, {{-6, 0, 30}}, {{-6, 0, 0}}, {{6, 0, 60}}, {{6, 0, 30}}, {{6, 0, 0}},
                                      {{-8, 0, 95}}, {{-10, 0, 95}}, {{-10, 0, 80}}, {{-3, -20, 40}}, {{8, 0, 95}}, {{10, 0, 95}}, {{10, 0, 80}}, {{12, -9, 68}}};
    for (size_t i = 0; i < NAMED; i++) {
        out->stands[i] = (Place){stands[i], NO_TURN};
    }
    /* a face on every joint: one corner on the joint and one a unit away in x and in y */
    for (int b = 0; b < 2; b++) {
        out->batches[b] = (Batch){.skin = {.texture = b ? 9 : 7}, .corners = out->corners[b]};
        for (int i = b ? ARM_R + 3 : 0; i < (b ? ARM_R + 4 : BODY_JOINTS); i++) {
            Face face;
            for (int k = 0; k < 3; k++) {
                face.corner[k] = (int)out->batches[b].corner_count;
                out->corners[b][out->batches[b].corner_count++] =
                    (Corner){.joint = i, .position = {{k == 1, k == 2, 0}}, .normal = {{0, 0, 127}}, .vertex = (size_t)i};
            }
            PUSH(&out->batches[b].faces, face);
        }
    }
    out->body = (Batches){out->batches, 2, 2};
}

static int named(const char *name) { return text_index(NAMES, NAMED, name); }

/* The fighter, whose body of the match has its palms a way from the elbow along the bone, which is 15.13 long. */
static SwingGoal goal_with(const Made *made, double reach)
{
    Corner *corners = mem(4, sizeof *corners);
    corners[0] = (Corner){.joint = named("forearm_r"), .position = vec_scaled((Vec){{-2, -9, -12}}, reach / sqrt(229))};
    corners[1] = (Corner){.joint = named("forearm_l"), .position = vec_scaled((Vec){{2, -9, -12}}, reach / sqrt(229))};
    corners[2] = (Corner){.joint = named("foot_r")};
    corners[3] = (Corner){.joint = named("foot_l")};
    Batch batch = {.skin = {.texture = 7}, .corners = corners, .corner_count = 4};
    Batches *worn = mem(1, sizeof *worn);
    PUSH(worn, batch);
    return (SwingGoal){.names = NAMES, .stands = made->stands, .idle = made->stands, .count = NAMED, .worn = worn, .hand = 1};
}

static Batches fitted(const SwingRig *rig, const Made *made)
{
    const SwingGoal goal = goal_with(made, 15);
    return swing_onto(rig, &made->body, made->parents, made->pose, BODY_JOINTS, &goal);
}

/* The corner on a joint of the body, or NULL if its face is gone. */
static const Corner *corner_of(const Batches *worn, int joint)
{
    for (size_t i = 0; i < worn->count; i++) {
        for (size_t k = 0; k < worn->items[i].corner_count; k += 3) {
            if (worn->items[i].corners[k].vertex == (size_t)joint) {
                return &worn->items[i].corners[k];
            }
        }
    }
    return nullptr;
}

static Vec stood(const Made *made, const Batches *worn, int joint)
{
    const Corner *corner = corner_of(worn, joint);
    NEED(corner, "the joint %d has no face", joint);
    return vec_add(made->stands[corner->joint].at, corner->position);
}

static bool lies_at(Vec a, double x, double y, double z) { return vec_apart(a, (Vec){{x, y, z}}) < 1e-9; }

static void a_bent_leg_stands_on_the_joints_of_a_fighter(void)
{
    Made made;
    make(&made, 30);
    const Batches worn = fitted(&RIG, &made);
    for (int side = 0; side < 2; side++) {
        const int leg = side ? LEG_L : LEG_R;
        const double x = side ? 6 : -6;
        CHECK(lies_at(stood(&made, &worn, leg), x, 0, 60) && lies_at(stood(&made, &worn, leg + 1), x, 0, 30) && lies_at(stood(&made, &worn, leg + 2), x, 0, 0));
        CHECK(corner_of(&worn, leg)->joint == named(side ? "thigh_l" : "thigh_r") && corner_of(&worn, leg + 2)->joint == named(side ? "foot_l" : "foot_r"));
        CHECK(fabs(corner_of(&worn, leg)->normal.v[0]) < 1e-9); /* the leg swings ahead and does not turn about itself */
        CHECK(fabs(vec_length(corner_of(&worn, leg)->normal) - 127) < 1e-9);
    }
    CHECK(made.corners[0][3 * LEG_R].joint == LEG_R && made.corners[0][3 * LEG_R].position.v[2] == 0); /* the body itself stays as it is */
}

static void joints_that_a_fighter_lacks_ride_on_the_one_above(void)
{
    Made made;
    make(&made, 0);
    const Batches worn = fitted(&RIG, &made);
    CHECK(corner_of(&worn, JAW)->joint == named("head") && corner_of(&worn, TOOTH)->joint == named("head") && corner_of(&worn, TAIL)->joint == named("pelvis"));
    CHECK(corner_of(&worn, TOOTH)->loose && !corner_of(&worn, JAW)->loose && !corner_of(&worn, HEAD)->loose && !corner_of(&worn, TAIL)->loose);
    const Vec head = stood(&made, &worn, HEAD), jaw = stood(&made, &worn, JAW);
    CHECK(lies_at(vec_minus(jaw, head), 0, -5 * 0.6, -5 * 0.6)); /* the head keeps its shape in the scale of the legs */
    CHECK(head.v[1] < -5 && head.v[2] > 95);                       /* and hangs ahead of the shoulders */
}

/* The hand joint of a fighter is the pivot of the weapon, so the right arm mirrors the left one and its hand follows the forearm. */
static void the_right_arm_mirrors_the_left_one(void)
{
    Made made;
    make(&made, 0);
    SwingRig bare = RIG;
    bare.held_joints[1] = MUZZLE;
    bare.held_textures[0] = 0;
    const Batches worn = fitted(&bare, &made);
    CHECK(corner_of(&worn, ARM_R + 3)->joint == named("forearm_r") && corner_of(&worn, ARM_L + 3)->joint == named("hand_l"));
    for (int link = 1; link < 4; link++) {
        const Vec right = stood(&made, &worn, ARM_R + link), left = stood(&made, &worn, ARM_L + link);
        CHECK(vec_apart(right, (Vec){{-left.v[0], left.v[1], left.v[2]}}) < 1); /* the faces of the body do not mirror */
    }
    bare.held_joints[0] = bare.held_joints[1] = 0;
    const Batches armed = fitted(&bare, &made);
    CHECK(corner_of(&armed, WEAPON) && corner_of(&armed, MUZZLE)->joint == named("forearm_r"));
}

/* A hand with skin follows its own joint, and lies in the idle clip where the forearm would carry it. */
static void a_right_hand_with_skin_follows_its_joint(void)
{
    Made made;
    make(&made, 0);
    SwingRig bare = RIG;
    bare.held_joints[0] = bare.held_textures[0] = 0;
    Place idle[NAMED];
    memcpy(idle, made.stands, sizeof idle);
    const int forearm = named("forearm_r"), hand = named("hand_r");
    idle[forearm].turn = (Quat){{sqrt(0.5), 0, 0, sqrt(0.5)}};
    idle[hand] = (Place){{{-3, -30, 70}}, {{0, sqrt(0.5), 0, sqrt(0.5)}}};
    SwingGoal goal = goal_with(&made, 15);
    goal.idle = idle;
    goal.hand_skin = true;
    const Batches worn = swing_onto(&bare, &made.body, made.parents, made.pose, BODY_JOINTS, &goal), ridden = fitted(&bare, &made);
    const Corner *own = corner_of(&worn, ARM_R + 3), *carried = corner_of(&ridden, ARM_R + 3);
    CHECK(own->joint == hand && carried->joint == forearm && corner_of(&worn, ARM_R + 2)->joint == forearm);
    const Vec at = vec_add(idle[hand].at, quat_rotate(idle[hand].turn, own->position));
    const Vec want = vec_add(idle[forearm].at, quat_rotate(idle[forearm].turn, carried->position));
    CHECK(vec_apart(at, want) < 1e-9);
    CHECK(vec_apart(quat_rotate(idle[hand].turn, own->normal), quat_rotate(idle[forearm].turn, carried->normal)) < 1e-9);
}

static void an_arm_without_a_hand_ends_in_its_forearm(void)
{
    Made made;
    make(&made, 0);
    SwingRig blade = RIG;
    blade.arms[SWING_LEFT][SWING_HAND] = -1;
    const Batches worn = fitted(&blade, &made);
    CHECK(corner_of(&worn, ARM_L + 3)->joint == named("forearm_l") && corner_of(&worn, ARM_L + 2)->joint == named("forearm_l"));
}

/* The weapon goes by its joint and by its texture in the hand. The joint that hangs on the weapon has a face of its own and stays, unless
 * it is named too, and the hand keeps its faces of another texture. */
static void a_modelled_weapon_is_left_out(void)
{
    Made made;
    make(&made, 0);
    const Batches worn = fitted(&RIG, &made);
    CHECK(worn.count == 1 && worn.items[0].skin.texture == 7 && !corner_of(&worn, WEAPON) && corner_of(&worn, MUZZLE) && corner_of(&worn, ARM_R + 3));
    CHECK(worn.items[0].faces.count == BODY_JOINTS - 1 && worn.items[0].corner_count == 3 * (BODY_JOINTS - 1));
    for (size_t f = 0; f < worn.items[0].faces.count; f++) {
        for (int k = 0; k < 3; k++) {
            CHECK((size_t)worn.items[0].faces.items[f].corner[k] < worn.items[0].corner_count);
        }
    }
    SwingRig both = RIG;
    both.held_joints[1] = MUZZLE;
    const Batches less = fitted(&both, &made);
    CHECK(!corner_of(&less, MUZZLE));
}

/* The hand of the body rides on the forearm there. Its joint lies 20 units under the elbow, and that of the fighter 12 units under it. */
static void what_lies_past_the_wrist_follows_a_hand_with_skin(void)
{
    Made made;
    make(&made, 0);
    SwingRig blade = RIG;
    blade.arms[SWING_LEFT][SWING_HAND] = -1;
    made.pose[ARM_L + 3].at.v[2] = -40;
    SwingGoal goal = goal_with(&made, 18);
    const Batches bare = swing_onto(&blade, &made.body, made.parents, made.pose, BODY_JOINTS, &goal);
    goal.hand_skin = true;
    const Batches worn = swing_onto(&blade, &made.body, made.parents, made.pose, BODY_JOINTS, &goal);
    CHECK(corner_of(&worn, ARM_L + 2)->joint == named("forearm_l") && corner_of(&worn, ARM_L + 3)->joint == named("hand_l"));
    const Vec bone = vec_minus(made.stands[named("hand_l")].at, made.stands[named("forearm_l")].at);
    const Vec blade_way = vec_minus(stood(&made, &worn, ARM_L + 3), stood(&made, &worn, ARM_L + 2));
    CHECK(vec_dot(blade_way, bone) > 0.999 * vec_length(blade_way) * vec_length(bone)); /* it points as the arm of the fighter does */
    CHECK(vec_apart(stood(&made, &worn, ARM_L + 3), stood(&made, &bare, ARM_L + 3)) < 1e-9);
}

static double lowest_of_foot(const Made *made, const Batches *worn)
{
    double low = INFINITY;
    for (size_t k = 0; k < worn->items[0].corner_count; k++) {
        const Corner *corner = &worn->items[0].corners[k];
        low = corner->vertex == LEG_R + 2 ? fmin(low, made->stands[corner->joint].at.v[2] + corner->position.v[2]) : low;
    }
    return low;
}

/* A foot may reach too little, too far or not at all under its joint. */
static void the_soles_stand_as_low_as_those_of_the_match(void)
{
    static const double reaches[] = {-4, -8, -40, 3};
    for (size_t i = 0; i < COUNT(reaches); i++) {
        Made made;
        make(&made, 0);
        for (int k = 0; k < 3; k++) {
            made.corners[0][3 * (LEG_R + 2) + k].position.v[2] = reaches[i];
        }
        SwingGoal goal = goal_with(&made, 15);
        goal.worn->items[0].corners[2].position.v[2] = -5;
        const Batches worn = swing_onto(&RIG, &made.body, made.parents, made.pose, BODY_JOINTS, &goal);
        CHECK(fabs(lowest_of_foot(&made, &worn) + 5) < 1e-9);
    }
}

static void a_second_head_turns_with_the_first(void)
{
    Made made;
    make(&made, 0);
    SwingRig twins = RIG;
    twins.second_head = TAIL;
    const Batches worn = fitted(&twins, &made), one = fitted(&RIG, &made);
    CHECK(corner_of(&worn, TAIL)->joint == named("head") && !corner_of(&worn, TAIL)->loose && corner_of(&one, TAIL)->joint == named("pelvis"));
}

/* The hold of a weapon looks for the palm beside the bone where the body of the match has it. */
static void a_palm_lies_where_that_of_the_match_does(void)
{
    Made made;
    make(&made, 0);
    SwingGoal goal = goal_with(&made, 15);
    const Vec want = {{9, -4, -11}};
    goal.worn->items[0].corners[1].position = want;
    Place idle[NAMED];
    memcpy(idle, made.stands, sizeof idle);
    idle[named("hand_l")].turn = (Quat){{0, 0.6, 0, 0.8}}; /* the hand joint turns in the idle clip, which moves no palm */
    goal.idle = idle;
    const Batches worn = swing_onto(&RIG, &made.body, made.parents, made.pose, BODY_JOINTS, &goal);
    const Corner *hand = corner_of(&worn, ARM_L + 3);
    const Vec at = vec_add(idle[hand->joint].at, quat_rotate(idle[hand->joint].turn, hand->position));
    CHECK(hand->joint == named("hand_l") && vec_apart(at, vec_add(idle[named("forearm_l")].at, want)) < 0.6);
}

/* The hand of the body lies 12 units from the elbow in the scale of the legs, and its far corner a little more. */
static void a_forearm_ends_where_that_of_the_match_does(void)
{
    Made made;
    make(&made, 0);
    const struct {
        double reach, want;
    } rows[] = {{12, 12}, {15, 15}, {40, 12 * 1.35}, {8, 12 * 0.75}, {2, sqrt(229)}}; /* the last is a stump */
    for (size_t i = 0; i < COUNT(rows); i++) {
        const SwingGoal goal = goal_with(&made, rows[i].reach);
        const Batches worn = swing_onto(&RIG, &made.body, made.parents, made.pose, BODY_JOINTS, &goal);
        const double far = vec_apart(stood(&made, &worn, ARM_L + 3), stood(&made, &worn, ARM_L + 2));
        CHECK(fabs(far - rows[i].want) < 0.05);
    }
    SwingGoal goal = goal_with(&made, 15);
    goal.worn->items[0].corner_count = 1;
    REFUSED("shows no forearm_l", (void)swing_onto(&RIG, &made.body, made.parents, made.pose, BODY_JOINTS, &goal));
}

/* The same texture stays on the rest of the body, as straps do. */
static void blades_on_the_forearms_are_left_out(void)
{
    Made made;
    make(&made, 0);
    SwingRig bladed = RIG;
    bladed.blades = 7;
    const Batches worn = fitted(&bladed, &made);
    CHECK(!corner_of(&worn, ARM_R + 2) && !corner_of(&worn, ARM_L + 2) && corner_of(&worn, ARM_R + 1) && corner_of(&worn, ARM_L + 3) && corner_of(&worn, CHEST));
    bladed.blades = 8;
    const Batches kept = fitted(&bladed, &made);
    CHECK(corner_of(&kept, ARM_R + 2) && corner_of(&kept, ARM_L + 2));
}

static void a_body_with_other_joints_is_refused(void)
{
    Made made;
    make(&made, 0);
    SwingRig headless = RIG, legless = RIG;
    headless.head = BODY_JOINTS;
    legless.legs[SWING_LEFT][SWING_FOOT] = -1;
    REFUSED("has no head", (void)fitted(&headless, &made));
    REFUSED("has no foot_l", (void)fitted(&legless, &made));
    made.corners[0][0].joint = BODY_JOINTS;
    REFUSED("a vertex of a body follows the joint", (void)fitted(&RIG, &made));
    make(&made, 0);
    made.pose[LEG_R + 1].at = (Vec){{0, 0, 50}};
    REFUSED("points away", (void)fitted(&RIG, &made));
}

void check_swing_rig(const SwingRig *rig, size_t joints)
{
    int named_joints[3 + SWING_SIDES * (SWING_LEG + SWING_ARM)] = {rig->pelvis, rig->chest, rig->head};
    size_t count = 3;
    for (int side = 0; side < SWING_SIDES; side++) {
        for (int link = 0; link < SWING_LEG; link++) {
            named_joints[count++] = rig->legs[side][link];
        }
        for (int link = 0; link < SWING_ARM; link++) {
            if (link != SWING_HAND || rig->arms[side][link] != -1) {
                named_joints[count++] = rig->arms[side][link];
            }
        }
    }
    CHECK(rig->arms[SWING_RIGHT][SWING_HAND] > 0); /* the hand that holds the weapon */
    CHECK(rig->second_head >= 0 && (size_t)rig->second_head < joints);
    for (size_t i = 0; i < count; i++) {
        CHECK(named_joints[i] >= 0 && (size_t)named_joints[i] < joints);
        for (size_t k = 0; k < i; k++) {
            CHECK(named_joints[i] != named_joints[k]);
        }
        CHECK(rig->second_head != named_joints[i] || !rig->second_head);
        for (int k = 0; k < SWING_HELD; k++) {
            CHECK(!rig->held_joints[k] || rig->held_joints[k] != named_joints[i]);
        }
    }
}

TestList swing_tests(void)
{
    static const Test tests[] = {
        {"a_bent_leg_stands_on_the_joints_of_a_fighter", a_bent_leg_stands_on_the_joints_of_a_fighter},
        {"joints_that_a_fighter_lacks_ride_on_the_one_above", joints_that_a_fighter_lacks_ride_on_the_one_above},
        {"the_right_arm_mirrors_the_left_one", the_right_arm_mirrors_the_left_one},
        {"a_right_hand_with_skin_follows_its_joint", a_right_hand_with_skin_follows_its_joint},
        {"an_arm_without_a_hand_ends_in_its_forearm", an_arm_without_a_hand_ends_in_its_forearm},
        {"a_modelled_weapon_is_left_out", a_modelled_weapon_is_left_out},
        {"what_lies_past_the_wrist_follows_a_hand_with_skin", what_lies_past_the_wrist_follows_a_hand_with_skin},
        {"the_soles_stand_as_low_as_those_of_the_match", the_soles_stand_as_low_as_those_of_the_match},
        {"a_second_head_turns_with_the_first", a_second_head_turns_with_the_first},
        {"a_palm_lies_where_that_of_the_match_does", a_palm_lies_where_that_of_the_match_does},
        {"a_forearm_ends_where_that_of_the_match_does", a_forearm_ends_where_that_of_the_match_does},
        {"blades_on_the_forearms_are_left_out", blades_on_the_forearms_are_left_out},
        {"a_body_with_other_joints_is_refused", a_body_with_other_joints_is_refused},
    };
    return (TestList){tests, COUNT(tests)};
}
