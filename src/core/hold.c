#include "core/hold.h"

#include <math.h>

#include "core/files.h"

static const double HAND = 0.08; /* metres of a forearm mesh, from its far end, that are the hand */
static const double SWAY = 12 * (M_PI / 180); /* the most that a clip turns the chest away from the line of fire */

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

Hold hold_read(const Json *spec, const Bones *bones, Bytes model)
{
    Hold out = {.blade = json_get_number(spec, "blade"), .on_forearm = !strcmp(json_get_text(spec, "carried"), "forearm")};
    json_numbers(json_get(spec, "grip"), out.grip.v, 3);
    json_numbers(json_get(spec, "foregrip"), out.foregrip.v, 3);
    json_numbers(json_get(spec, "bend"), out.bend.v, 3);
    Skinned skin = model_vertices(model);
    for (int side = RIGHT; side <= LEFT; side++) {
        Arm arm = arm_of(bones, side);
        json_numbers(json_get(spec, "fingers")->items[side], out.fingers[side].v, 3);
        out.palms[side] = palm_of(&skin, bones, &arm, out.on_forearm);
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

/* How far a joint has turned about the up axis from its rest, read from its left, which a lean does not tip. */
static double yaw_of(const Bones *bones, const Place *pose, int joint)
{
    Quat lean = quat_multiply(world(bones, pose)[joint].turn, quat_inverse(world(bones, bones->rest)[joint].turn));
    Vec level = quat_rotate(lean, (Vec){{1, 0, 0}});
    return atan2(-level.v[2], level.v[0]);
}

/* The chest sways about a stance in which the support shoulder leads. The head stays on the line it looked along. */
static void turn_chest(const Hold *hold, const Bones *bones, Place *pose)
{
    int chest = text_index(bones->names, bones->count, "chest"), head = text_index(bones->names, bones->count, "head");
    NEED(chest >= 0, "a figure without a chest joint cannot hold a weapon");
    Quat looked = head >= 0 ? world(bones, pose)[head].turn : NO_TURN;
    double yaw = yaw_of(bones, pose, chest);
    double half = (SWAY * tanh(yaw / SWAY) - yaw - hold->blade * (M_PI / 180)) / 2;
    face(bones, pose, chest, quat_multiply((Quat){{0, sin(half), 0, cos(half)}}, world(bones, pose)[chest].turn));
    if (head >= 0) {
        face(bones, pose, head, looked);
    }
}

Place *hold_pose(const Hold *hold, const Bones *bones, const Place *pose)
{
    Place *out = mem(bones->count, sizeof *out);
    memcpy(out, pose, bones->count * sizeof *out);
    turn_chest(hold, bones, out);
    Arm arms[] = {arm_of(bones, RIGHT), arm_of(bones, LEFT)};
    const Place *now = world(bones, out);
    const int *trigger = arms[RIGHT].joint;
    double length = vec_apart(now[trigger[0]].at, now[trigger[1]].at) + vec_apart(now[trigger[1]].at, now[trigger[2]].at);
    Vec sockets[2] = {vec_add(now[trigger[0]].at, vec_scaled(hold->grip, length))};
    sockets[LEFT] = vec_add(sockets[RIGHT], vec_scaled(hold->foregrip, length));
    Vec poles[2] = {{{-hold->bend.v[0], hold->bend.v[1], hold->bend.v[2]}}, hold->bend};
    for (int side = RIGHT; side <= LEFT; side++) {
        const Arm *arm = &arms[side];
        Quat facing = facing_of(hold, bones, arm, side);
        if (!hold->on_forearm) {
            Vec wrist = vec_minus(sockets[side], quat_rotate(facing, hold->palms[side]));
            reach(bones, out, arm, wrist, poles[side], nullptr);
            face(bones, out, arm->joint[2], facing);
            continue;
        }
        reach(bones, out, arm, sockets[side], poles[side], &hold->palms[side]);
        if (side == RIGHT) {
            face(bones, out, arm->joint[2], facing);
        } else {
            out[arm->joint[2]].turn = bones->rest[arm->joint[2]].turn;
        }
    }
    return out;
}
