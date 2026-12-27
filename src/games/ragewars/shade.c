/* The light that the game gives a vertex. The brightness setting of the player stays at its default. */
#include <math.h>

#include "games/ragewars/ragewars.h"

static const double DARKEST = 5, BRIGHTEST = 255;
static const double STEPS = 64;            /* steps of the game's tables of distances */
static const double AMBIENT = 0.2196078598; /* the share of the level's own sun that every side gets */
enum { SUN = 17 };                         /* where level_info.bin holds the way to the sun, three signed bytes */

static Vec unit(Vec v)
{
    double length = vec_length(v);
    return length > 0 ? (Vec){{v.v[0] / length, v.v[1] / length, v.v[2] / length}} : v;
}

RageLights rage_lights(const RageSector *sector, size_t number, const Vec *day)
{
    const RagePiece *piece = &sector->pieces[number];
    RageLights out = {.day = day};
    for (size_t i = 0; i < sector->volume_count && out.count < COUNT(out.items); i++) {
        const RageVolume *volume = &sector->volumes[i];
        bool touches = !volume->chosen || ints_index(&volume->members, (int)number) >= 0;
        for (int k = 0; k < 3; k++) {
            touches = touches && piece->high.v[k] > volume->low.v[k] && piece->low.v[k] < volume->high.v[k];
        }
        if (touches) {
            out.items[out.count++] = volume;
        }
    }
    return out;
}

/* A squared distance as the tables of the game hold it. */
static double stepped(double square) { return floor(square * STEPS) / STEPS; }

/* How far a place in a volume lies from its middle, from 0 to 1, and the way of the light there. False for a place outside. */
static bool away_from(const RageVolume *volume, Vec local, double *away, Vec *way)
{
    *way = unit(local);
    *away = 0;
    if (volume->shape == VOLUME_BALL) {
        double square = vec_dot(local, local);
        *away = sqrt(sqrt(stepped(square)));
        return square <= 1;
    }
    if (volume->shape == VOLUME_CONE) {
        double square = local.v[1] * local.v[1] + local.v[2] * local.v[2];
        if (local.v[0] <= 0 || square > local.v[0] * local.v[0]) {
            return false;
        }
        *away = sqrt(stepped(square)) / local.v[0];
    } else if (volume->shape == VOLUME_BLOCK) {
        *away = fmax(fabs(local.v[0]), fmax(fabs(local.v[1]), fabs(local.v[2])));
        *way = unit(volume->axis);
    }
    return true;
}

double rage_reaches(const RageVolume *volume, Vec place, Vec normal)
{
    Vec local = matrix_apply(&volume->into, place), way;
    double away;
    for (int k = 0; k < 3; k++) {
        if (place.v[k] < volume->low.v[k] || place.v[k] >= volume->high.v[k] || local.v[k] <= -1 || local.v[k] >= 1) {
            return 0;
        }
    }
    if (!away_from(volume, local, &away, &way)) {
        return 0;
    }
    double near = 1 - away, amount = near < volume->falloff ? near / volume->falloff : 1;
    double towards = fmax(0, -vec_dot(way, unit(matrix_way(&volume->into, normal))));
    amount = fmax(0, amount * (volume->least + towards * (1 - volume->least)));
    return volume->darkens ? -amount : amount;
}

Vec rage_sun(Bytes info)
{
    return unit((Vec){{s8(info, SUN), s8(info, SUN + 1), s8(info, SUN + 2)}});
}

Vec rage_shade(Vec baked, Vec place, Vec normal, const RageLights *lights)
{
    Vec sum = baked;
    if (lights->day) {
        double grey = (fmax(0, vec_dot(normal, *lights->day)) + AMBIENT) * 255;
        sum = vec_add(sum, (Vec){{grey, grey, grey}});
    }
    for (size_t i = 0; i < lights->count; i++) {
        double amount = rage_reaches(lights->items[i], place, normal);
        if (amount != 0) {
            sum = vec_add(sum, vec_scaled(lights->items[i]->colour, amount));
        }
    }
    for (int k = 0; k < 3; k++) {
        sum.v[k] = floor(fmin(BRIGHTEST, fmax(DARKEST, sum.v[k])));
    }
    return sum;
}
