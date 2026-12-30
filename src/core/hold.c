#include "core/hold.h"

#include <math.h>

#include "core/files.h"

static const double HAND = 0.08; /* metres of a forearm mesh, from its far end, that are the hand */
static const double SWAY = 12 * (M_PI / 180); /* the most that a clip turns the chest away from the line of fire */
static const double RISE = 0.03;     /* arm lengths that the left palm lies over the right one on a barrel */
static const double STRAIGHT = 0.97; /* the share of its length that an arm stretches to for a barrel, so the elbow keeps a bend */
static const double FOLDED = 0.85;   /* the least arm lengths from the shoulder to an authored grip, under which the arm looks tiny */

/* The joints of one arm, from the shoulder to the wrist. */
typedef struct {
    int joint[3];
} Arm;

static Arm arm_of(const Bones *bones, int side)
{
    static const char *const parts[] = {"upper_arm", "forearm", "hand"};
    Arm out;
    for (int i = 0; i < 3; i++) {
        out.joint[i] = text_index(bones->names, bones->count, text("%s_%c", parts[i], "rl"[side]));
        NEED(out.joint[i] >= 0, "a figure without the joint %s_%c cannot hold a weapon", parts[i], "rl"[side]);
    }
    return out;
}

static Vec direction(Vec a)
{
    double length = vec_length(a);
    NEED(length >= 1e-9, "a hold needs a direction, and one of its vectors has no length");
    return vec_scaled(a, 1 / length);
}

/* The shortest turn that takes one direction to another. */
static Quat arc(Vec from, Vec to)
{
    Vec a = direction(from), b = direction(to);
    double w = 1 + vec_dot(a, b);
    if (w < 1e-9) { /* opposite: half a turn about any axis across the first */
        Vec axis = direction(fabs(a.v[2]) < 0.9 ? (Vec){{-a.v[1], a.v[0], 0}} : (Vec){{0, -a.v[2], a.v[1]}});
        return (Quat){{axis.v[0], axis.v[1], axis.v[2], 0}};
    }
    Vec c = vec_cross(a, b);
    double x = c.v[0], y = c.v[1], z = c.v[2], length = sqrt(x * x + y * y + z * z + w * w);
    return (Quat){{x / length, y / length, z / length, w / length}};
}

static Place *world(const Bones *bones, const Place *pose) { return world_of(bones->parents, pose, bones->count); }

/* Gives a joint a facing in the space of the model. */
static void face(const Bones *bones, Place *pose, int joint, Quat facing)
{
    int parent = bones->parents[joint];
    Quat above = parent >= 0 ? world(bones, pose)[parent].turn : NO_TURN;
    pose[joint].turn = quat_multiply(quat_inverse(above), facing);
}

/* Where the second bone ends: at the hand joint, or at a tip in the space of the forearm. */
static Vec arm_end(const Bones *bones, const Place *pose, const Arm *arm, const Vec *tip)
{
    const Place *now = world(bones, pose);
    const Place *forearm = &now[arm->joint[1]];
    return tip ? vec_add(forearm->at, quat_rotate(forearm->turn, *tip)) : now[arm->joint[2]].at;
}

/* Two bones: the end of the arm goes to a target, or as near as the arm is long, and the elbow leans towards a pole. */
static void reach(const Bones *bones, Place *pose, const Arm *arm, Vec target, Vec pole, const Vec *tip)
{
    const Place *now = world(bones, pose);
    Vec top = now[arm->joint[0]].at, middle = now[arm->joint[1]].at, end = arm_end(bones, pose, arm, tip);
    double first = vec_apart(top, middle), second = vec_apart(middle, end);
    Vec to = vec_minus(target, top), along = direction(to);
    double far = fmin(fmax(vec_length(to), fabs(first - second) + 1e-4), first + second - 1e-4);
    Vec across = direction(vec_minus(pole, vec_scaled(along, vec_dot(pole, along))));
    double cosine = (pow(first, 2) + pow(far, 2) - pow(second, 2)) / (2 * first * far);
    double angle = acos(fmax(-1, fmin(1, cosine)));
    Vec elbow = vec_add(vec_scaled(along, first * cos(angle)), vec_scaled(across, first * sin(angle)));
    face(bones, pose, arm->joint[0], quat_multiply(arc(vec_minus(middle, top), elbow), now[arm->joint[0]].turn));
    Place bent = world(bones, pose)[arm->joint[1]];
    Vec now_along = vec_minus(arm_end(bones, pose, arm, tip), bent.at);
    face(bones, pose, arm->joint[1], quat_multiply(arc(now_along, vec_minus(vec_scaled(along, far), elbow)), bent.turn));
}

typedef struct {
    Vec *items;
    int *joints;
    size_t count;
} Skinned;

static Skinned model_vertices(Bytes model)
{
    Bytes blob;
    const Json *document = glb_parts(model, &blob);
    const Json *primitives = json_get(json_get(document, "meshes")->items[0], "primitives");
    struct {
        Vec *items;
        size_t count, room;
    } points = {0};
    Ints joints = {0};
    for (size_t i = 0; i < primitives->count; i++) {
        const Json *attributes = json_get(primitives->items[i], "attributes");
        Doubles at = glb_numbers(document, blob, json_get_int(attributes, "POSITION"), nullptr);
        Doubles bound = glb_numbers(document, blob, json_get_int(attributes, "JOINTS_0"), nullptr);
        NEED(at.count / 3 == bound.count / 4, "a model binds another number of vertices than it holds");
        for (size_t k = 0; k < at.count / 3; k++) {
            PUSH(&points, (Vec){{at.items[3 * k], at.items[3 * k + 1], at.items[3 * k + 2]}});
            PUSH(&joints, (int)bound.items[4 * k]);
        }
    }
    return (Skinned){points.items, joints.items, points.count};
}

/* The middle of the vertices of a hand, or of the far end of a forearm with what of the hand lies there. */
static Vec palm_of(const Skinned *skin, const Bones *bones, const Arm *arm, bool on_forearm)
{
    int hand = arm->joint[2], forearm = arm->joint[1], carrier = on_forearm ? forearm : hand;
    const Place *bind = world(bones, bones->rest);
    double far = 0, low[3], high[3];
    size_t count = 0;
    for (size_t i = 0; on_forearm && i < skin->count; i++) {
        if (skin->joints[i] == hand || skin->joints[i] == forearm) {
            far = fmax(far, vec_apart(skin->items[i], bind[forearm].at));
        }
    }
    for (size_t i = 0; i < skin->count; i++) {
        const double *at = skin->items[i].v;
        bool part = on_forearm ? (skin->joints[i] == hand || skin->joints[i] == forearm) &&
                                     vec_apart(skin->items[i], bind[forearm].at) > far - HAND
                               : skin->joints[i] == hand;
        for (int k = 0; part && k < 3; k++) {
            low[k] = !count || at[k] < low[k] ? at[k] : low[k];
            high[k] = !count || at[k] > high[k] ? at[k] : high[k];
        }
        count += part;
    }
    NEED(count, "the model has no vertex for the palm that %s carries", bones->names[carrier]);
    Vec middle = {{(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2}};
    return quat_rotate(quat_inverse(bind[carrier].turn), vec_minus(middle, bind[carrier].at));
}

static double arm_length(const Place *now, const Arm *arm)
{
    return vec_apart(now[arm->joint[0]].at, now[arm->joint[1]].at) + vec_apart(now[arm->joint[1]].at, now[arm->joint[2]].at);
}

/* The palm of a side in a pose. */
static Vec palm_at(const Hold *hold, const Bones *bones, const Place *pose, int side)
{
    Arm arm = arm_of(bones, side);
    Place carrier = world(bones, pose)[arm.joint[hold->on_forearm ? 1 : 2]];
    return vec_add(carrier.at, quat_rotate(carrier.turn, hold->palms[side]));
}

/* How far a joint has turned about the up axis from its rest, read from its left, which a lean does not tip. */
static double yaw_of(const Bones *bones, const Place *pose, int joint)
{
    Quat lean = quat_multiply(world(bones, pose)[joint].turn, quat_inverse(world(bones, bones->rest)[joint].turn));
    Vec level = quat_rotate(lean, (Vec){{1, 0, 0}});
    return atan2(-level.v[2], level.v[0]);
}

static int chest_of(const Bones *bones)
{
    int chest = text_index(bones->names, bones->count, "chest");
    NEED(chest >= 0, "a figure without a chest joint cannot hold a weapon");
    return chest;
}

/* The arms as the idle clip of the source carries them. */
static void arms_of_source(Hold *hold, const Bones *bones, const Place *idle)
{
    const Place *now = world(bones, idle);
    Arm right = arm_of(bones, RIGHT);
    double length = arm_length(now, &right);
    Vec palms[] = {palm_at(hold, bones, idle, RIGHT), palm_at(hold, bones, idle, LEFT)};
    hold->grip = vec_scaled(vec_minus(palms[RIGHT], now[right.joint[0]].at), 1 / length);
    double ahead = (palms[LEFT].v[2] - palms[RIGHT].v[2]) / length;
    NEED(hold->free_left || ahead > 0, "the idle clip holds the left hand behind the right one, so it carries no weapon");
    hold->foregrip = (Vec){{0, RISE, ahead}};
    for (int side = RIGHT; side <= LEFT; side++) {
        Arm arm = arm_of(bones, side);
        Vec along = direction(vec_minus(palms[side], now[arm.joint[0]].at));
        Vec elbow = vec_minus(now[arm.joint[1]].at, now[arm.joint[0]].at);
        hold->bends[side] = direction(vec_minus(elbow, vec_scaled(along, vec_dot(elbow, along))));
    }
    hold->stand = hold->centre = yaw_of(bones, idle, chest_of(bones));
}

static void arms_of_author(Hold *hold, const Json *arms)
{
    json_numbers(json_get(arms, "grip"), hold->grip.v, 3);
    NEED(vec_length(hold->grip) >= FOLDED, "an authored grip %.2f arm lengths from the shoulder folds the arm", vec_length(hold->grip));
    json_numbers(json_get(arms, "foregrip"), hold->foregrip.v, 3);
    for (int side = RIGHT; side <= LEFT; side++) {
        json_numbers(json_get(arms, "bends")->items[side], hold->bends[side].v, 3);
    }
    hold->stand = -json_get_number(arms, "blade") * (M_PI / 180);
}

Hold hold_read(const Json *spec, const Bones *bones, Bytes model, const Place *idle)
{
    Hold out = {.on_forearm = !strcmp(json_get_text(spec, "carried"), "forearm"),
                .free_left = !strcmp(json_get_text(spec, "left"), "free")};
    bool authored = !strcmp(json_get_text(spec, "arms"), "authored");
    const Json *arms = json_find(spec, "authored");
    NEED(authored == (arms != nullptr), "a hold has the member authored with authored arms and only then");
    if (authored) {
        arms_of_author(&out, arms);
    }
    Skinned skin = model_vertices(model);
    for (int side = RIGHT; side <= LEFT; side++) {
        Arm arm = arm_of(bones, side);
        json_numbers(json_get(spec, "fingers")->items[side], out.fingers[side].v, 3);
        out.palms[side] = palm_of(&skin, bones, &arm, out.on_forearm);
    }
    if (!authored) {
        arms_of_source(&out, bones, idle);
    }
    return out;
}

/* The facing of a hand. One that carries its palm lays it the way the fingers state. A hand on a forearm that carries the palm
 * keeps the facing of the model. */
static Quat facing_of(const Hold *hold, const Bones *bones, const Arm *arm, int side)
{
    Quat turn = world(bones, bones->rest)[arm->joint[2]].turn;
    return hold->on_forearm ? turn : quat_multiply(arc(quat_rotate(turn, hold->palms[side]), hold->fingers[side]), turn);
}

Vec hold_seat(const Hold *hold, const Bones *bones, const Place *pose)
{
    if (!hold->on_forearm) {
        return hold->palms[RIGHT];
    }
    Arm arm = arm_of(bones, RIGHT);
    Place hand = world(bones, pose)[arm.joint[2]];
    return quat_rotate(quat_inverse(hand.turn), vec_minus(arm_end(bones, pose, &arm, &hold->palms[RIGHT]), hand.at));
}

/* The chest sways about the stance of the hold. The head stays on the line it looked along. */
static void turn_chest(const Hold *hold, const Bones *bones, Place *pose)
{
    int chest = chest_of(bones), head = text_index(bones->names, bones->count, "head");
    Quat looked = head >= 0 ? world(bones, pose)[head].turn : NO_TURN;
    double yaw = yaw_of(bones, pose, chest);
    double half = (SWAY * tanh((yaw - hold->centre) / SWAY) + hold->stand - yaw) / 2;
    face(bones, pose, chest, quat_multiply((Quat){{0, sin(half), 0, cos(half)}}, world(bones, pose)[chest].turn));
    if (head >= 0) {
        face(bones, pose, head, looked);
    }
}

/* How far a target slides back along the barrel, as a share of the way to the grip, until the arm reaches it. */
static double slide(Vec top, Vec target, Vec barrel, double reach)
{
    Vec off = vec_minus(target, top);
    double square = vec_dot(barrel, barrel), along = vec_dot(off, barrel), over = vec_dot(off, off) - reach * reach;
    if (over <= 0 || square <= 0) {
        return 0;
    }
    return fmax(0, fmin(1, (along - sqrt(fmax(along * along - square * over, 0))) / square));
}

/* The place of the left hand joint, or of the palm on a forearm, on the barrel. */
static Vec on_barrel(const Hold *hold, const Bones *bones, const Place *pose, Vec target, double length)
{
    Arm arm = arm_of(bones, LEFT);
    const Place *now = world(bones, pose);
    Vec elbow = now[arm.joint[1]].at, end = arm_end(bones, pose, &arm, hold->on_forearm ? &hold->palms[LEFT] : nullptr);
    double reach = STRAIGHT * (vec_apart(now[arm.joint[0]].at, elbow) + vec_apart(elbow, end));
    Vec barrel = vec_scaled(hold->foregrip, length);
    return vec_minus(target, vec_scaled(barrel, slide(now[arm.joint[0]].at, target, barrel, reach)));
}

Place *hold_pose(const Hold *hold, const Bones *bones, const Place *pose)
{
    Place *out = mem(bones->count, sizeof *out);
    memcpy(out, pose, bones->count * sizeof *out);
    turn_chest(hold, bones, out);
    Arm arms[] = {arm_of(bones, RIGHT), arm_of(bones, LEFT)};
    const Place *now = world(bones, out);
    double length = arm_length(now, &arms[RIGHT]);
    Vec sockets[2] = {vec_add(now[arms[RIGHT].joint[0]].at, vec_scaled(hold->grip, length))};
    sockets[LEFT] = hold->free_left ? palm_at(hold, bones, pose, LEFT) : vec_add(sockets[RIGHT], vec_scaled(hold->foregrip, length));
    for (int side = RIGHT; side <= LEFT; side++) {
        const Arm *arm = &arms[side];
        bool freed = side == LEFT && hold->free_left;
        Quat facing = freed ? world(bones, pose)[arm->joint[2]].turn : facing_of(hold, bones, arm, side);
        if (!hold->on_forearm) {
            Vec wrist = vec_minus(sockets[side], quat_rotate(facing, hold->palms[side]));
            wrist = side == LEFT && !freed ? on_barrel(hold, bones, out, wrist, length) : wrist;
            reach(bones, out, arm, wrist, hold->bends[side], nullptr);
            face(bones, out, arm->joint[2], facing);
            continue;
        }
        Vec palm = side == LEFT && !freed ? on_barrel(hold, bones, out, sockets[side], length) : sockets[side];
        reach(bones, out, arm, palm, hold->bends[side], &hold->palms[side]);
        if (side == RIGHT) {
            face(bones, out, arm->joint[2], facing);
        } else {
            out[arm->joint[2]].turn = bones->rest[arm->joint[2]].turn;
        }
    }
    return out;
}
