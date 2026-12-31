#include "core/audit.h"

#include <math.h>

#include "core/figure_read.h"
#include "core/files.h"
#include "core/number.h"
#include "core/skin.h"

static const double SAME_BONE = 0.01; /* the share by which a bone may differ from the source */
static const double HELD_LEAST = 0.2, HELD_MOST = 1.6; /* metres of the longest side of a held weapon */
static const char *const SIDES[] = {"right", "left"};

/* The shoulder, the elbow and the wrist of a side. */
typedef struct {
    int joint[3];
} Limb;

static Limb limb_of(const Bones *bones, const char *id, int side)
{
    static const char *const parts[] = {"upper_arm", "forearm", "hand"};
    Limb out;
    for (int i = 0; i < 3; i++) {
        out.joint[i] = text_index(bones->names, bones->count, text("%s_%c", parts[i], "rl"[side]));
        NEED(out.joint[i] >= 0, "the audit finds no joint %s_%c in %s", parts[i], "rl"[side], id);
    }
    return out;
}

static double reach_of(const Place *now, const Limb *limb)
{
    Vec top = now[limb->joint[0]].at, elbow = now[limb->joint[1]].at, wrist = now[limb->joint[2]].at;
    double whole = vec_apart(top, elbow) + vec_apart(elbow, wrist);
    NEED(whole > 0, "an arm has no length");
    return vec_apart(top, wrist) / whole;
}

/* The way from the line between shoulder and wrist to the elbow. A straight arm has none and answers no length. */
static Vec elbow_of(const Place *now, const Limb *limb)
{
    Vec top = now[limb->joint[0]].at, bend = vec_minus(now[limb->joint[1]].at, top), along = vec_minus(now[limb->joint[2]].at, top);
    double square = vec_dot(along, along);
    Vec out = square > 0 ? vec_minus(bend, vec_scaled(along, vec_dot(bend, along) / square)) : bend;
    double length = vec_length(out);
    return length > 1e-6 ? vec_scaled(out, 1 / length) : (Vec){0};
}

static AuditClip clip_of(const Bones *bones, const Limb limbs[static 2], const Json *row, const Poses *frames)
{
    AuditClip out = {json_get_text(row, "name"), json_get_int(row, "source_clip"), {INFINITY, INFINITY}};
    for (size_t f = 0; f < frames->count; f++) {
        const Place *now = world_of(bones->parents, frames->items[f], bones->count);
        for (int side = 0; side < 2; side++) {
            out.reach[side] = fmin(out.reach[side], reach_of(now, &limbs[side]));
        }
    }
    return out;
}

static void read_idle(AuditFigure *out, const Bones *bones, const Limb limbs[static 2], const Place *pose)
{
    const Place *now = world_of(bones->parents, pose, bones->count);
    for (int side = 0; side < 2; side++) {
        for (int bone = 0; bone < 2; bone++) {
            out->bones[side][bone] = vec_apart(now[limbs[side].joint[bone]].at, now[limbs[side].joint[bone + 1]].at);
        }
        out->reach[side] = reach_of(now, &limbs[side]);
        out->elbows[side] = elbow_of(now, &limbs[side]);
    }
}

static AuditFigure figure_of(const Pack *pack, const char *id)
{
    const char *base = text("data/%s/%s", pack->id, id);
    const Bones bones = figure_bones(pack_json(pack, text("%s/rig.json", base)), pack_bytes(pack, text("models/%s/%s.glb", pack->id, id)));
    const Json *rows = json_get(pack_json(pack, text("%s/clips.json", base)), "clips");
    const Bytes body = pack_bytes(pack, text("%s/clips.bin", base));
    const Limb limbs[] = {limb_of(&bones, id, 0), limb_of(&bones, id, 1)};
    AuditFigure out = {.id = id, .clips = mem(rows->count, sizeof *out.clips), .clip_count = rows->count};
    bool idle = false;
    for (size_t i = 0; i < rows->count; i++) {
        const Poses frames = figure_frames(body, rows->items[i], bones.count);
        NEED(frames.count, "%s has a clip without a frame", id);
        out.clips[i] = clip_of(&bones, limbs, rows->items[i], &frames);
        if (!strcmp(out.clips[i].name, "idle_breath")) {
            idle = true;
            read_idle(&out, &bones, limbs, frames.items[0]);
        }
    }
    NEED(idle, "%s has no idle clip to audit its arms in", id);
    return out;
}

AuditFigures audit_figures(const Pack *pack)
{
    AuditFigures out = {0};
    const char *start = text("data/%s/", pack->id);
    for (size_t i = 0; i < pack->count; i++) {
        const char *path = pack->items[i].path, *end = strrchr(path, '/');
        if (!strncmp(path, start, strlen(start)) && end && !strcmp(end, "/rig.json")) {
            const char *id = path + strlen(start);
            PUSH(&out, figure_of(pack, text("%.*s", (int)(end - id), id)));
        }
    }
    return out;
}

static const AuditFigure *figure_named(const AuditFigures *figures, const char *id)
{
    for (size_t i = 0; i < figures->count; i++) {
        if (!strcmp(figures->items[i].id, id)) {
            return &figures->items[i];
        }
    }
    fail("the source has no figure %s", id);
}

/* The clip of the source with the name, or the one that a clip of a new name was made over. */
static const AuditClip *clip_under(const AuditFigure *source, const AuditClip *clip)
{
    const AuditClip *out = nullptr;
    for (size_t i = 0; i < source->clip_count; i++) {
        if (!strcmp(source->clips[i].name, clip->name)) {
            return &source->clips[i];
        }
        out = !out && source->clips[i].source == clip->source ? &source->clips[i] : out;
    }
    NEED(out, "%s: %s comes from the clip %lld, which its game does not give it", source->id, clip->name, (long long)clip->source);
    return out;
}

static double degrees_apart(Vec a, Vec b) { return acos(fmax(-1, fmin(1, vec_dot(a, b)))) * (180 / M_PI); }

static void check_arms(const AuditFigure *now, const AuditFigure *source, const AuditRules *rules)
{
    for (int side = 0; side < 2; side++) {
        for (int bone = 0; bone < 2; bone++) {
            double part = now->bones[side][bone] / source->bones[side][bone];
            NEED(fabs(part - 1) <= SAME_BONE, "%s: the %s %s has %.3f of the length in its game", now->id, SIDES[side],
                 bone ? "forearm" : "upper arm", part);
        }
        bool bent = vec_length(now->elbows[side]) > 0 && vec_length(source->elbows[side]) > 0;
        double off = bent ? degrees_apart(now->elbows[side], source->elbows[side]) : 0;
        NEED(rules->elbow <= 0 || off <= rules->elbow, "%s: the %s elbow points %.0f degrees away from where its game holds it", now->id,
             SIDES[side], off);
    }
}

void audit_moves(const Pack *pack)
{
    const AuditFigures now = audit_figures(pack);
    for (size_t k = 0; k < now.count; k++) {
        for (size_t n = 0; n < COUNT(CLIP_NAMES); n++) {
            bool there = false;
            for (size_t i = 0; i < now.items[k].clip_count; i++) {
                there = there || !strcmp(now.items[k].clips[i].name, CLIP_NAMES[n]);
            }
            NEED(there, "%s lacks the clip %s, which the game asks of every fighter", now.items[k].id, CLIP_NAMES[n]);
        }
    }
}

static void check_clips(const AuditFigure *now, const AuditFigure *source, const AuditRules *rules)
{
    for (size_t i = 0; i < now->clip_count; i++) {
        const AuditClip *clip = &now->clips[i], *same = clip_under(source, clip);
        NEED(same->source == clip->source, "%s: %s plays the clip %lld and its game the clip %lld", now->id, clip->name,
             (long long)clip->source, (long long)same->source);
        for (int side = 0; side < 2; side++) {
            double shown = fmin(source->reach[side], same->reach[side]);
            NEED(clip->reach[side] >= rules->reach * shown, "%s: %s folds the %s arm to %.2f of its length, and its game shows %.2f", now->id,
                 clip->name, SIDES[side], clip->reach[side], shown);
        }
    }
}

/* Whether the owner of a kind has a sound for a cue. The table lists what each owner is missing. */
static bool has_cue(const Json *table, const char *kind, const char *id, const char *cue)
{
    const Json *owners = json_get(table, "owners");
    for (size_t i = 0; i < owners->count; i++) {
        const Json *owner = json_get(owners->items[i], "owner"), *missing = json_get(owners->items[i], "missing");
        if (strcmp(json_get_text(owner, "kind"), kind) != 0 || strcmp(json_get_text(owner, "id"), id) != 0) {
            continue;
        }
        for (size_t k = 0; k < missing->count; k++) {
            if (!strcmp(missing->items[k]->text, cue)) {
                return false;
            }
        }
        return true;
    }
    fail("the cue table does not know the %s %s", kind, id);
}

typedef struct {
    double spin;
    bool taken, comes_back;
} Shown;

static bool fits(const Shown *shown, const AuditMotion *motion, bool turning, double spin)
{
    return shown->spin == (turning ? spin : motion->spin) && shown->comes_back == motion->comes_back;
}

static Shown look_of(const Json *table, const Json *look, const char *voice)
{
    const Json *motion = json_get(look, "animation");
    NEED(json_get_number(motion, "bob_height") == 0 && json_get_number(motion, "pulse") == 0,
         "the pickup %s rises or beats, and no pickup of its game does", voice);
    return (Shown){json_get_number(motion, "spin"), has_cue(table, "pickup", voice, "pickup"), has_cue(table, "pickup", voice, "respawn")};
}

/* A pickup with one look may be of the story or of a match alone, so it has to fit one of the two. */
static void check_pickup(const Json *table, const Json *row, const AuditRules *rules)
{
    const char *id = json_get_text(row, "id");
    const Json *match = json_find(row, "multiplayer");
    bool turning = rules->turning && !strncmp(id, rules->turning, strlen(rules->turning));
    Shown base = look_of(table, json_get(row, "base"), id);
    if (!strcmp(json_get_text(row, "role"), "flag")) {
        NEED(base.spin == 0, "the flag %s turns", id);
        return;
    }
    bool good = base.taken && (fits(&base, &rules->story, turning, rules->match.spin) || (!match && fits(&base, &rules->match, false, 0)));
    NEED(good, "the pickup %s does not turn or sound as in its game", id);
    if (match) {
        Shown other = look_of(table, match, text("%s.multiplayer", id));
        NEED(other.taken && fits(&other, &rules->match, false, 0), "the pickup %s of a match does not turn or sound as in its game", id);
    }
}

static void check_sounds(const Pack *pack, const AuditRules *rules)
{
    const char *pickups = text("data/%s/pickups.json", pack->id), *cues = text("data/%s/cues.json", pack->id);
    if (!pack_find(pack, pickups)) {
        return;
    }
    const Json *table = pack_json(pack, cues), *rows = json_get(pack_json(pack, pickups), "pickups"), *owners = json_get(table, "owners");
    for (size_t i = 0; i < rows->count; i++) {
        check_pickup(table, rows->items[i], rules);
    }
    /* a blade that a fighter starts with lies nowhere, so its game has no sound for finding it */
    for (size_t i = 0; i < owners->count; i++) {
        const Json *owner = json_get(owners->items[i], "owner");
        const char *id = json_get_text(owner, "id");
        if (!strcmp(json_get_text(owner, "kind"), "weapon") && !has_cue(table, "weapon", id, "pickup")) {
            for (size_t k = 0; k < rows->count; k++) {
                NEED(strcmp(json_get_text(rows->items[k], "id"), text("weapon_%s", id)) != 0,
                     "the weapon %s lies as a pickup and has no sound as it is taken", id);
            }
        }
    }
}

/* The longest side of the box around a still model, in metres. */
static double longest_side(Bytes model)
{
    Bytes blob;
    const Json *document = glb_parts(model, &blob), *meshes = json_get(document, "meshes");
    double low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY}, out = 0;
    for (size_t m = 0; m < meshes->count; m++) {
        const Json *primitives = json_get(meshes->items[m], "primitives");
        for (size_t p = 0; p < primitives->count; p++) {
            const Doubles at = glb_numbers(document, blob, json_get_int(json_get(primitives->items[p], "attributes"), "POSITION"), nullptr);
            for (size_t i = 0; i < at.count; i++) {
                low[i % 3] = fmin(low[i % 3], at.items[i]);
                high[i % 3] = fmax(high[i % 3], at.items[i]);
            }
        }
    }
    for (int k = 0; k < 3; k++) {
        out = fmax(out, high[k] - low[k]);
    }
    return out;
}

static void check_weapons(const Pack *pack)
{
    static const char file[] = "/weapon.json";
    for (size_t i = 0; i < pack->count; i++) {
        const char *path = pack->items[i].path, *end = strrchr(path, '/');
        if (!end || strcmp(end, file) != 0) {
            continue;
        }
        const Json *weapon = pack_json(pack, path);
        double size = longest_side(pack_bytes(pack, json_get_text(weapon, "model_world")));
        NEED(size >= HELD_LEAST && size <= HELD_MOST, "the weapon %s is %.2f m long in a hand", json_get_text(weapon, "id"), size);
    }
}

void audit_check(const Pack *pack, const AuditFigures *source, const AuditRules *rules)
{
    const AuditFigures now = audit_figures(pack);
    NEED(now.count == source->count, "the pack holds %zu figures and its source %zu", now.count, source->count);
    for (size_t i = 0; i < now.count; i++) {
        const AuditFigure *before = figure_named(source, now.items[i].id);
        check_arms(&now.items[i], before, rules);
        check_clips(&now.items[i], before, rules);
    }
    check_weapons(pack);
    check_sounds(pack, rules);
}

static Json *pair(double now, double source)
{
    return JSON_NEW({"pack", json_tidy(rounded(now, 3))}, {"source", json_tidy(rounded(source, 3))});
}

Json *audit_report(const Pack *pack, const AuditFigures *source)
{
    const AuditFigures now = audit_figures(pack);
    Json *out = json_list();
    for (size_t i = 0; i < now.count; i++) {
        const AuditFigure *figure = &now.items[i], *before = figure_named(source, figure->id);
        Json *row = JSON_NEW({"fighter", json_text(figure->id)});
        for (int side = 0; side < 2; side++) {
            Json *folds = json_object_of(nullptr, 0);
            for (size_t k = 0; k < figure->clip_count; k++) {
                json_set(folds, figure->clips[k].name, json_tidy(rounded(figure->clips[k].reach[side], 3)));
            }
            json_set(row, SIDES[side],
                     JSON_NEW({"upper_arm", pair(figure->bones[side][0], before->bones[side][0])},
                              {"forearm", pair(figure->bones[side][1], before->bones[side][1])},
                              {"reach", pair(figure->reach[side], before->reach[side])},
                              {"elbow_degrees_off", json_tidy(rounded(degrees_apart(figure->elbows[side], before->elbows[side]), 0))},
                              {"least_reach_of_clips", folds}));
        }
        json_push(out, row);
    }
    return JSON_NEW({"pack", json_text(pack->id)}, {"fighters", out});
}
