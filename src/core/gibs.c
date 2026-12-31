#include "core/gibs.h"

#include <math.h>

#include "core/gib_skin.h"

enum { TORSO, HEAD, LEFT_ARM, RIGHT_ARM, LEFT_LEG, RIGHT_LEG, PARTS };
static const char *const PART_NAMES[PARTS] = {"torso", "head", "left_arm", "right_arm", "left_leg", "right_leg"};

/* The joint that starts each limb and the next one along it. */
static const char *const LIMBS[PARTS][2] = {[LEFT_ARM] = {"upper_arm_l", "forearm_l"}, [RIGHT_ARM] = {"upper_arm_r", "forearm_r"},
                                            [LEFT_LEG] = {"thigh_l", "shin_l"},        [RIGHT_LEG] = {"thigh_r", "shin_r"}};
/* Joints of the torso that some skeletons hang on the neck or on an arm. */
static const char *const TRUNK[] = {"clavicle_l", "clavicle_r", "breast_l", "breast_r"};

typedef struct {
    int *owners; /* the part of each joint */
    GibRegion regions[PARTS];
} Sheet;

/* ---- the search for the cuts ---- */

/* The places of a cut go along a line in steps of this share of its length. */
static const double STEP = 0.05;
enum { STEPS = 20 };
static const double GRAIN = 1e-5;      /* metres. Places and normals are written to this */
static const double CLEAR = 1e-4;      /* metres between a plane and the skin around its cut, so no rounding moves a vertex over it */
static const double ROOM = 0.01;       /* metres of the bounds around the skin of a part */
static const double HEAD_RING = 0.3;   /* metres. A shorter cut takes the tip of a loose neck and not a head */
static const double LIMB_RING = 0.75;  /* the same for a limb, as a share of its upper half */
static const double STRAY = 0.05;      /* square metres of the skin of another part that a cut may take along */
/* What a cut costs, in metres of its length. */
static const double PER_AREA = 8;      /* a square metre on the wrong side */
static const double PER_STRAY = 10;    /* a square metre of another part, on top */
static const double PER_LOOP = 0.3;    /* a second loop, or a loose end where the skin is open */
static const double HEAD_AT = 0.4;     /* the share of the way from the shoulders to the middle of the head where a neck is */
static const double PER_HEAD_WAY = 1;  /* the whole line away from there */
static const double PER_LIMB_WAY = 0.5;

/* One end of the line that a cut draws over a face. It lies on an edge, which two faces share. */
typedef struct {
    int low, high;
    size_t uses;
    int root;
} End;

/* The line of a cut around the skin. */
typedef struct {
    double length;
    size_t loops, loose;
    double clear; /* the least way from the plane to a corner of a face that it cuts */
} Ring;

typedef struct {
    const GibSkin *skin;
    const int *owners;
    GibSearch search;
    double *areas; /* of each face */
    bool *taken;   /* the vertices of the parts before */
    End *ends;
} Planner;

typedef struct {
    bool found;
    double cost;
    GibRegion region;
} Best;

static double rounded(double value) { return round(value / GRAIN) * GRAIN; }

static Vec vec_rounded(Vec a) { return (Vec){{rounded(a.v[0]), rounded(a.v[1]), rounded(a.v[2])}}; }

static bool under(const GibSkin *skin, int joint, int top)
{
    while (joint >= 0 && joint != top && text_index(TRUNK, COUNT(TRUNK), skin->joints[joint]) < 0) {
        joint = skin->parents[joint];
    }
    return joint == top;
}

/* Gives each joint to a part. The neck goes with the head, where a skeleton has one. */
static int *owners_of(const GibSkin *skin, const char *fighter)
{
    int *out = mem(skin->joint_count, sizeof *out);
    const char *const head = text_index(skin->joints, skin->joint_count, "neck") >= 0 ? "neck" : "head";
    for (int part = HEAD; part < PARTS; part++) {
        const char *name = part == HEAD ? head : LIMBS[part][0];
        int top = text_index(skin->joints, skin->joint_count, name);
        NEED(top >= 0, "%s has no joint %s to cut its %s at", fighter, name, PART_NAMES[part]);
        for (size_t i = 0; i < skin->joint_count; i++) {
            out[i] = under(skin, (int)i, top) ? part : out[i];
        }
    }
    return out;
}

static Vec stand_of(const GibSkin *skin, const char *fighter, const char *joint)
{
    int at = text_index(skin->joints, skin->joint_count, joint);
    NEED(at >= 0, "%s has no joint %s", fighter, joint);
    return skin->stands[at];
}

static int end_root(End *ends, int at)
{
    while (ends[at].root != at) {
        at = ends[at].root = ends[ends[at].root].root;
    }
    return at;
}

static int end_at(End *ends, size_t *count, int a, int b)
{
    int low = a < b ? a : b, high = a < b ? b : a;
    size_t at = 0;
    while (at < *count && (ends[at].low != low || ends[at].high != high)) {
        at++;
    }
    if (at == *count) {
        ends[(*count)++] = (End){low, high, 0, (int)at};
    }
    ends[at].uses++;
    return (int)at;
}

/* Follows the plane over each face that has skin on both sides of the cut. */
static Ring ring_of(Planner *planner, const GibRegion *region)
{
    const GibSkin *skin = planner->skin;
    const bool *part = planner->search.part;
    Ring out = {.clear = INFINITY};
    size_t count = 0;
    for (size_t f = 0; f < skin->face_count; f++) {
        Vec at[2];
        int ends[2];
        size_t held = 0;
        for (int k = 0; k < 3; k++) {
            int a = skin->same[skin->faces[f].corner[k]], b = skin->same[skin->faces[f].corner[(k + 1) % 3]];
            if (part[a] == part[b]) {
                continue;
            }
            double from = gib_beyond(region, skin->places[a]), to = gib_beyond(region, skin->places[b]);
            out.clear = fmin(out.clear, fmin(fabs(from), fabs(to)));
            at[held] = vec_add(skin->places[a], vec_scaled(vec_minus(skin->places[b], skin->places[a]), from / (from - to)));
            ends[held++] = end_at(planner->ends, &count, a, b);
        }
        if (held == 2) {
            int one = end_root(planner->ends, ends[0]), other = end_root(planner->ends, ends[1]);
            planner->ends[one].root = other;
            out.length += vec_apart(at[0], at[1]);
        }
    }
    for (size_t i = 0; i < count; i++) {
        out.loops += planner->ends[i].root == (int)i;
        out.loose += planner->ends[i].uses % 2;
    }
    return out;
}

/* The skin on the wrong side of a cut in square metres, and how much of it is of another part. */
static void misplaced(const Planner *planner, int part, double *wrong, double *stray)
{
    const GibSkin *skin = planner->skin;
    *wrong = *stray = 0;
    for (size_t f = 0; f < skin->face_count; f++) {
        double inside = 0, own = 0, other = 0;
        for (int k = 0; k < 3; k++) {
            int vertex = skin->faces[f].corner[k], owner = planner->owners[skin->bones[vertex]];
            inside += planner->search.part[vertex];
            own += owner == part;
            other += owner != part && owner != TORSO;
        }
        *wrong += planner->areas[f] * (own * (3 - inside) + (3 - own) * inside) / 9;
        *stray += planner->areas[f] * other * inside / 9;
    }
}

/* Weighs one plane and keeps it when it costs less than the best one. */
static void try_plane(Planner *planner, int part, Vec point, Vec way, double least, double detour, Best *best)
{
    const GibSkin *skin = planner->skin;
    GibRegion region = {.low = {{-INFINITY, -INFINITY, -INFINITY}}, .high = {{INFINITY, INFINITY, INFINITY}}, .point = vec_rounded(point),
                        .normal = vec_rounded(vec_scaled(way, 1 / vec_length(way)))};
    gib_search(&planner->search, skin, &region, planner->owners, part);
    for (size_t i = 0; i < skin->count; i++) {
        if (planner->search.part[i] && planner->taken[i]) {
            return;
        }
    }
    Ring ring = ring_of(planner, &region);
    double wrong, stray;
    misplaced(planner, part, &wrong, &stray);
    if (!ring.loops || ring.length < least || ring.clear < CLEAR || stray > STRAY) {
        return;
    }
    double cost = ring.length + PER_AREA * wrong + PER_STRAY * stray + PER_LOOP * (double)(ring.loops - 1 + ring.loose) + detour;
    if (!best->found || cost < best->cost) {
        *best = (Best){true, cost, region};
    }
}

/* The head sits over the shoulders or in front of them. */
static void try_head(Planner *planner, const char *fighter, Best *best)
{
    static const double up_front[][2] = {{0.97, -0.26}, {1, 0}, {0.97, 0.26}, {0.87, 0.5}, {0.71, 0.71}, {0.5, 0.87}, {0.26, 0.97}, {0, 1}};
    static const double aside[] = {-0.2, 0, 0.2};
    const GibSkin *skin = planner->skin;
    Vec from = vec_scaled(vec_add(stand_of(skin, fighter, LIMBS[LEFT_ARM][0]), stand_of(skin, fighter, LIMBS[RIGHT_ARM][0])), 0.5);
    Vec middle = {0};
    double count = 0;
    for (size_t i = 0; i < skin->count; i++) {
        if (planner->owners[skin->bones[i]] == HEAD) {
            middle = vec_add(middle, skin->places[i]);
            count++;
        }
    }
    NEED(count > 0, "%s has no skin on its head", fighter);
    Vec line = vec_minus(vec_scaled(middle, 1 / count), from);
    for (int step = 0; step < STEPS; step++) {
        double share = step * STEP;
        for (size_t u = 0; u < COUNT(up_front); u++) {
            for (size_t a = 0; a < COUNT(aside); a++) {
                try_plane(planner, HEAD, vec_add(from, vec_scaled(line, share)), (Vec){{aside[a], up_front[u][0], up_front[u][1]}}, HEAD_RING,
                          PER_HEAD_WAY * fabs(share - HEAD_AT), best);
            }
        }
    }
}

/* A limb is cut across, or slanted so that the plane runs from its outside down into the armpit or the crotch. */
static void try_limb(Planner *planner, const char *fighter, int part, Best *best)
{
    static const double outward[] = {0, 0.25, 0.5, 0.8, 1.2, 2, 4}, front[] = {0, -0.3, 0.3};
    double side = part == LEFT_ARM || part == LEFT_LEG ? 1 : -1;
    Vec from = stand_of(planner->skin, fighter, LIMBS[part][0]);
    Vec line = vec_minus(stand_of(planner->skin, fighter, LIMBS[part][1]), from);
    double length = vec_length(line);
    NEED(length > 0, "%s: the joint %s has no length", fighter, LIMBS[part][0]);
    for (int step = 0; step < STEPS; step++) {
        double share = step * STEP;
        for (size_t o = 0; o < COUNT(outward); o++) {
            for (size_t f = 0; f < COUNT(front); f++) {
                Vec way = vec_add(vec_scaled(line, 1 / length), (Vec){{side * outward[o], 0, front[f]}});
                try_plane(planner, part, vec_add(from, vec_scaled(line, share)), way, LIMB_RING * length, PER_LIMB_WAY * share, best);
            }
        }
    }
}

/* Lays the bounds around the vertices of the faces that are chosen or, for the torso, are not. */
static void bound(const GibSkin *skin, const bool *chosen, bool wanted, GibRegion *region)
{
    region->low = (Vec){{INFINITY, INFINITY, INFINITY}};
    region->high = (Vec){{-INFINITY, -INFINITY, -INFINITY}};
    for (size_t i = 0; i < 3 * skin->face_count; i++) {
        int vertex = skin->faces[i / 3].corner[i % 3];
        for (int axis = 0; chosen[vertex] == wanted && axis < 3; axis++) {
            region->low.v[axis] = fmin(region->low.v[axis], rounded(skin->places[vertex].v[axis] - ROOM));
            region->high.v[axis] = fmax(region->high.v[axis], rounded(skin->places[vertex].v[axis] + ROOM));
        }
    }
}

static Sheet plan(const GibSkin *skin, const char *fighter)
{
    Sheet out = {.owners = owners_of(skin, fighter)};
    Planner planner = {.skin = skin, .owners = out.owners, .search = gib_search_new(skin), .areas = mem(skin->face_count, sizeof(double)),
                       .taken = mem(skin->count, sizeof(bool)), .ends = mem(3 * skin->face_count, sizeof(End))};
    for (size_t f = 0; f < skin->face_count; f++) {
        const int *corner = skin->faces[f].corner;
        Vec first = skin->places[corner[0]];
        planner.areas[f] = vec_length(vec_cross(vec_minus(skin->places[corner[1]], first), vec_minus(skin->places[corner[2]], first))) / 2;
    }
    for (int part = HEAD; part < PARTS; part++) {
        Best best = {0};
        if (part == HEAD) {
            try_head(&planner, fighter, &best);
        } else {
            try_limb(&planner, fighter, part, &best);
        }
        NEED(best.found, "%s: no plane cuts its %s from its torso", fighter, PART_NAMES[part]);
        gib_search(&planner.search, skin, &best.region, out.owners, part);
        for (size_t i = 0; i < skin->count; i++) {
            planner.taken[i] = planner.taken[i] || planner.search.part[i];
        }
        bound(skin, planner.search.part, true, &best.region);
        out.regions[part] = best.region;
    }
    bound(skin, planner.taken, false, &out.regions[TORSO]);
    return out;
}

/* ---- the file ---- */

static const char *sheet_path(const Pack *pack, const char *fighter) { return text("data/%s/%s/gibs.json", pack->id, fighter); }

static Json *part_row(const GibSkin *skin, const Sheet *sheet, int part)
{
    const GibRegion *region = &sheet->regions[part];
    Json *row = JSON_NEW({"part", json_text(PART_NAMES[part])}, {"low", json_floats(region->low.v, 3)},
                         {"high", json_floats(region->high.v, 3)});
    if (part != TORSO) {
        Json *joints = json_list();
        for (size_t i = 0; i < skin->joint_count; i++) {
            if (sheet->owners[i] == part) {
                json_push(joints, json_text(skin->joints[i]));
            }
        }
        json_set(row, "joints", joints);
        json_set(row, "point", json_floats(region->point.v, 3));
        json_set(row, "normal", json_floats(region->normal.v, 3));
    }
    return row;
}

/* The pictures are those that the game holds for every pack. */
static Json *skin_row(Cuts cuts)
{
    static const double steel[] = {0.05, 0.05, 0.06};
    if (cuts == CUTS_METAL) {
        return JSON_NEW({"texture", json_text("textures/gibs/metal.png")}, {"color", json_floats(steel, 3)}, {"oil", json_bool(true)});
    }
    return JSON_NEW({"texture", json_text("textures/gibs/flesh.png")}, {"oil", json_bool(false)});
}

static const char *model_path(const Pack *pack, const char *fighter) { return text("models/%s/%s.glb", pack->id, fighter); }

void gibs_add(Pack *pack, const char *fighter, Cuts cuts, Json *sources)
{
    NEED(cuts == CUTS_NONE || cuts == CUTS_FLESH || cuts == CUTS_METAL, "%s does not say what its cuts show", fighter);
    if (cuts == CUTS_NONE) {
        return;
    }
    GibSkin skin = gib_skin_read(pack, fighter, model_path(pack, fighter));
    gib_skin_weld(&skin, GIB_WELD);
    const Sheet sheet = plan(&skin, fighter);
    Json *parts = json_list();
    for (int part = 0; part < PARTS; part++) {
        json_push(parts, part_row(&skin, &sheet, part));
    }
    const Json *file = JSON_NEW({"schema", json_text("motech.gibs/1")}, {"parts", parts}, {"skin", skin_row(cuts)});
    pack_add(pack, sheet_path(pack, fighter), json_write(file, false), sources);
}

/* ---- the check ---- */

static Sheet read_sheet(const GibSkin *skin, const Json *file, const char *path)
{
    static const double UNIT = 1e-3; /* the slack that the game gives a normal */
    const Json *parts = json_get(file, "parts");
    Sheet out = {.owners = mem(skin->joint_count, sizeof *out.owners)};
    bool held[PARTS] = {0};
    for (size_t i = 0; i < parts->count; i++) {
        const Json *row = parts->items[i];
        int part = text_index(PART_NAMES, PARTS, json_get_text(row, "part"));
        NEED(part >= 0 && !held[part], "%s: a part stands twice or is none of a body", path);
        held[part] = true;
        const char *name = PART_NAMES[part];
        GibRegion *region = &out.regions[part];
        json_numbers(json_get(row, "low"), region->low.v, 3);
        json_numbers(json_get(row, "high"), region->high.v, 3);
        for (int axis = 0; axis < 3; axis++) {
            NEED(region->low.v[axis] < region->high.v[axis], "%s: the bounds of %s hold nothing", path, name);
        }
        const Json *joints = json_find(row, "joints");
        if (part == TORSO) {
            NEED(row->count == 3, "%s: the torso has bounds alone", path);
            continue;
        }
        NEED(joints && joints->count, "%s: %s names no joints", path, name);
        json_numbers(json_get(row, "point"), region->point.v, 3);
        json_numbers(json_get(row, "normal"), region->normal.v, 3);
        NEED(fabs(vec_length(region->normal) - 1) <= UNIT, "%s: the normal of %s is not of length 1", path, name);
        for (size_t k = 0; k < joints->count; k++) {
            int joint = text_index(skin->joints, skin->joint_count, joints->items[k]->text);
            NEED(joint >= 0, "%s: %s names the joint %s, which the rig does not have", path, name, joints->items[k]->text);
            NEED(out.owners[joint] == TORSO, "%s: the joint %s belongs to two parts", path, joints->items[k]->text);
            out.owners[joint] = part;
        }
    }
    for (int part = 0; part < PARTS; part++) {
        NEED(held[part], "%s: %s is missing", path, PART_NAMES[part]);
    }
    return out;
}

void gibs_widen(Pack *pack, const char *fighter, const char *model)
{
    const char *path = sheet_path(pack, fighter);
    PackFile *file = pack_find(pack, path);
    if (!file) {
        return;
    }
    Json *document = pack_json(pack, path);
    const Json *rows = json_get(document, "parts");
    GibSkin skin = gib_skin_read(pack, fighter, model);
    gib_skin_weld(&skin, GIB_WELD);
    const Sheet sheet = read_sheet(&skin, document, path);
    GibSearch search = gib_search_new(&skin);
    bool *taken = mem(skin.count, sizeof *taken);
    GibRegion held[PARTS];
    for (int part = HEAD; part < PARTS; part++) {
        GibRegion open = sheet.regions[part];
        open.low = (Vec){{-INFINITY, -INFINITY, -INFINITY}};
        open.high = (Vec){{INFINITY, INFINITY, INFINITY}};
        gib_search(&search, &skin, &open, sheet.owners, part);
        bound(&skin, search.part, true, &held[part]);
        for (size_t i = 0; i < skin.count; i++) {
            taken[i] = taken[i] || search.part[i];
        }
    }
    bound(&skin, taken, false, &held[TORSO]);
    for (size_t i = 0; i < rows->count; i++) {
        const int part = text_index(PART_NAMES, PARTS, json_get_text(rows->items[i], "part"));
        Vec low = sheet.regions[part].low, high = sheet.regions[part].high;
        for (int axis = 0; axis < 3; axis++) {
            low.v[axis] = fmin(low.v[axis], held[part].low.v[axis]);
            high.v[axis] = fmax(high.v[axis], held[part].high.v[axis]);
        }
        json_set(rows->items[i], "low", json_floats(low.v, 3));
        json_set(rows->items[i], "high", json_floats(high.v, 3));
    }
    file->data = json_write(document, false);
}

/* Each part has skin, one cut and room in its bounds, and shares no skin. */
static void check_fit(const GibSkin *skin, const Sheet *sheet, const char *path)
{
    GibSearch search = gib_search_new(skin);
    bool *taken = mem(skin->count, sizeof *taken);
    for (int part = HEAD; part < PARTS; part++) {
        const GibRegion *region = &sheet->regions[part];
        const char *name = PART_NAMES[part];
        bool found = false, cut_through = false;
        gib_search(&search, skin, region, sheet->owners, part);
        for (size_t i = 0; i < 3 * skin->face_count; i++) {
            int a = skin->faces[i / 3].corner[i % 3], b = skin->faces[i / 3].corner[(i + 1) % 3];
            bool from = search.part[a], to = search.part[b];
            found = found || from;
            cut_through = cut_through || from != to;
            NEED(from == to || gib_beyond(region, skin->places[from ? b : a]) <= 0, "%s: %s has skin past its bounds", path, name);
            NEED(!from || !taken[a], "%s: %s shares skin with another part", path, name);
        }
        NEED(found, "%s: %s has no skin of its joints beyond its cut and in its bounds", path, name);
        NEED(cut_through, "%s: %s is cut where it has no skin", path, name);
        for (size_t i = 0; i < skin->count; i++) {
            taken[i] = taken[i] || search.part[i];
        }
    }
    bool rest = false;
    for (size_t i = 0; i < 3 * skin->face_count; i++) {
        int vertex = skin->faces[i / 3].corner[i % 3];
        rest = rest || !taken[vertex];
        NEED(taken[vertex] || gib_within(&sheet->regions[TORSO], skin->places[vertex]), "%s: torso has skin past its bounds", path);
    }
    NEED(rest, "%s: torso has no skin", path);
}

static void check_model(const Pack *pack, const char *fighter, const char *model, const char *path)
{
    GibSkin skin = gib_skin_read(pack, fighter, model);
    const Sheet sheet = read_sheet(&skin, pack_json(pack, path), path);
    /* The game joins vertices of different joints when their numbers come out the same, which its rounding decides. The sheet has to
     * fit either way. */
    check_fit(&skin, &sheet, path);
    gib_skin_weld(&skin, GIB_WELD);
    check_fit(&skin, &sheet, path);
}

void gibs_check(const Pack *pack)
{
    const char *folder = text("data/%s/", pack->id), *ending = "/gibs.json";
    for (size_t i = 0; i < pack->count; i++) {
        const char *path = pack->items[i].path;
        size_t size = strlen(path), front = strlen(folder), tail = strlen(ending);
        if (size <= front + tail || strncmp(path, folder, front) || strcmp(path + size - tail, ending)) {
            continue;
        }
        const char *fighter = text("%.*s", (int)(size - front - tail), path + front);
        check_model(pack, fighter, model_path(pack, fighter), path);
        const char *looks = text("data/%s/%s/skins.json", pack->id, fighter);
        const Json *skins = pack_find(pack, looks) ? json_get(pack_json(pack, looks), "skins") : json_list();
        for (size_t k = 0; k < skins->count; k++) {
            check_model(pack, fighter, json_get_text(skins->items[k], "model"), path);
        }
    }
}
