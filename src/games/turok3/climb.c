/* The ladders of a Turok 3 arena for its bots.
 *
 * The core finds a ladder whose floors lie within a step of its foot and of its head. The matches also climb walls that begin under the
 * floor before them, and walls with a ramp behind the head that rises on. Those are found here. */
#include <math.h>

#include "core/ladder.h"
#include "core/number.h"
#include "games/turok3/turok3.h"

static const double STEP = 0.6144;  /* metres that the game steps up or down */
static const double BESIDE = 1.25;  /* metres from a wall to the middle of a fighter who stands clear of it and of the ledge */
static const double UPRIGHT = 0.35; /* a face whose normal rises or sinks by less than this is a face to climb */
static const double STAND = 0.7;    /* a face whose normal rises by more than this is a floor */
static const double TOUCH = 1e-4;   /* metres within which two corners are one */
static const double EVEN = 1e-5, STEEP = 4e-4; /* how far the rise of a normal lies over and under that of 45 degrees */
static const double EASE = 0.01;    /* metres that the top of a ramp sinks */

/* The box around the faces of one wall. */
typedef struct {
    Vec low, high;
} Box;

static bool reaches(const Box *box, const Triangle *t)
{
    for (int i = 0; i < 3; i++) {
        const double *at = t->corner[i].v;
        bool in = true;
        for (int k = 0; k < 3; k++) {
            in = in && at[k] >= box->low.v[k] - TOUCH && at[k] <= box->high.v[k] + TOUCH;
        }
        if (in) {
            return true;
        }
    }
    return false;
}

static void grow(Box *box, const Triangle *t)
{
    for (int i = 0; i < 9; i++) {
        box->low.v[i % 3] = fmin(box->low.v[i % 3], t->corner[i / 3].v[i % 3]);
        box->high.v[i % 3] = fmax(box->high.v[i % 3], t->corner[i / 3].v[i % 3]);
    }
}

/* The highest or the lowest floor at a place between two heights. */
static bool floor_between(const Triangles *solid, Vec at, double low, double high, bool highest, double *found)
{
    bool any = false;
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        Vec normal = triangle_normal(corner);
        double height;
        if (normal.v[1] > STAND * vec_length(normal) && triangle_over(corner, at.v[0], at.v[2], 1e-4, &height) && height >= low &&
            height <= high && (!any || (height > *found) == highest)) {
            *found = height;
            any = true;
        }
    }
    return any;
}

static bool held(const Json *rows, Vec middle)
{
    for (size_t i = 0; i < rows->count; i++) {
        Vec foot, head;
        json_numbers(json_get(rows->items[i], "foot"), foot.v, 3);
        json_numbers(json_get(rows->items[i], "head"), head.v, 3);
        Vec at = vec_scaled(vec_add(foot, head), 0.5);
        if (length_of((double[]){at.v[0] - middle.v[0], at.v[2] - middle.v[2]}, 2) < BESIDE) {
            return true;
        }
    }
    return false;
}

static Json *row_end(Vec at, double height)
{
    return json_floats((double[]){rounded(at.v[0], 4), rounded(height, 4), rounded(at.v[2], 4)}, 3);
}

/* The ladder of a wall that faces one level way, or NULL. */
static Json *wall_row(const Triangles *solid, const Triangle *face, const Box *box)
{
    Vec normal = triangle_normal(face->corner);
    double size = vec_length(normal), level = length_of((double[]){normal.v[0], normal.v[2]}, 2), foot, head;
    if (!(fabs(normal.v[1]) < UPRIGHT * size)) {
        return nullptr;
    }
    Vec middle = vec_scaled(vec_add(box->low, box->high), 0.5), way = {{BESIDE * normal.v[0] / level, 0, BESIDE * normal.v[2] / level}};
    Vec before = vec_add(middle, way), behind = vec_minus(middle, way);
    double top = box->high.v[1];
    if (!floor_between(solid, before, box->low.v[1] - STEP, top - STEP, true, &foot) ||
        !floor_between(solid, behind, top - STEP, top + STEP + BESIDE, false, &head)) {
        return nullptr;
    }
    return head > foot + STEP ? JSON_NEW({"foot", row_end(before, foot)}, {"head", row_end(behind, head)}) : nullptr;
}

void ease_ramps(Triangles *solid)
{
    struct {
        Vec *items;
        size_t count, room;
    } tops = {0};
    for (size_t i = 0; i < solid->count; i++) {
        const Vec *corner = solid->items[i].corner;
        Vec normal = triangle_normal(corner);
        double top = fmax(fmax(corner[0].v[1], corner[1].v[1]), corner[2].v[1]);
        double over = normal.v[1] / vec_length(normal) - sqrt(0.5);
        for (int k = 0; k < 3 && over < EVEN && over > -STEEP; k++) {
            if (top - corner[k].v[1] < TOUCH) {
                PUSH(&tops, corner[k]);
            }
        }
    }
    for (size_t i = 0; i < 3 * solid->count; i++) {
        Vec *corner = &solid->items[i / 3].corner[i % 3];
        bool found = false;
        for (size_t k = 0; k < tops.count && !found; k++) {
            found = vec_apart(*corner, tops.items[k]) < TOUCH;
        }
        corner->v[1] -= found ? EASE : 0;
    }
}

Json *climb_rows(const Triangles *solid)
{
    Json *out = ladder_rows(solid, SURFACE_CLIMB);
    uint8_t *done = mem(solid->count, 1);
    for (size_t i = 0; i < solid->count; i++) {
        const Triangle *face = &solid->items[i];
        if (done[i] || face->surface != SURFACE_CLIMB) {
            continue;
        }
        Box box = {face->corner[0], face->corner[0]};
        grow(&box, face);
        done[i] = 1;
        for (bool grew = true; grew;) {
            grew = false;
            for (size_t k = i + 1; k < solid->count; k++) {
                if (!done[k] && solid->items[k].surface == SURFACE_CLIMB && reaches(&box, &solid->items[k])) {
                    grow(&box, &solid->items[k]);
                    done[k] = 1;
                    grew = true;
                }
            }
        }
        Json *row = held(out, vec_scaled(vec_add(box.low, box.high), 0.5)) ? nullptr : wall_row(solid, face, &box);
        if (row) {
            json_push(out, row);
        }
    }
    return out;
}
