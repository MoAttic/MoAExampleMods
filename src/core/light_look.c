#include "core/light_look.h"

#include <math.h>
#include <stdlib.h>

#include "core/number.h"

static const double LUMA[3] = {0.2126, 0.7152, 0.0722};
static const double KNEE = 0.6; /* the share of the ceiling below which light shows as it is */

double look_luma(Vec light) { return LUMA[0] * light.v[0] + LUMA[1] * light.v[1] + LUMA[2] * light.v[2]; }
double look_decoded(double stored) { return stored <= 0.04045 ? stored / 12.92 : pow((stored + 0.055) / 1.055, 2.4); }
double look_encoded(double light) { return light <= 0.0031308 ? light * 12.92 : 1.055 * pow(light, 1 / 2.4) - 0.055; }

double look_brings_back(double vertex, double paint)
{
    double stored = look_encoded(paint);
    return stored > 1e-4 ? look_decoded(stored * vertex) / paint : vertex;
}

Vec look_bend(Vec light, double ceiling)
{
    double peak = fmax(light.v[0], fmax(light.v[1], light.v[2])), knee = KNEE * ceiling, room = ceiling - knee;
    return peak <= knee ? light : vec_scaled(light, (knee + room * (1 - exp((knee - peak) / room))) / peak);
}

Vec look_shown(Vec light, double exposure, double ceiling)
{
    Vec bent = look_bend(vec_scaled(light, exposure), ceiling);
    return (Vec){{look_encoded(bent.v[0]), look_encoded(bent.v[1]), look_encoded(bent.v[2])}};
}

static int by_value(const void *a, const void *b)
{
    const Weighed *x = a, *y = b;
    if (x->value != y->value) {
        return x->value < y->value ? -1 : 1;
    }
    return (x->weight > y->weight) - (x->weight < y->weight);
}

double look_floor_of(Weighed *rows, size_t count, double percentile)
{
    double *weights = mem(count, sizeof *weights), reached = 0;
    for (size_t i = 0; i < count; i++) {
        NEED(rows[i].weight >= 0, "a surface is below zero");
        weights[i] = rows[i].weight;
    }
    double wanted = total(weights, count) * percentile / 100;
    NEED(wanted > 0, "the dark floor needs a surface");
    qsort(rows, count, sizeof *rows, by_value);
    for (size_t i = 0; i < count; i++) {
        reached += rows[i].weight;
        if (reached >= wanted) {
            return rows[i].value;
        }
    }
    return rows[count - 1].value;
}

double look_expose(Weighed *rows, size_t count, double percentile, double target, double ceiling)
{
    double wanted = look_decoded(target);
    NEED(wanted > 0 && wanted <= KNEE * ceiling, "a dark floor of %.4f does not lie between black and the bend of bright light", target);
    double floor = look_floor_of(rows, count, percentile);
    NEED(floor > 0, "the darkest %g percent of the level get no light, so no exposure shows them", percentile);
    return wanted / floor;
}

double look_key_to_fill(const Vec *key, const Vec *fill, const double *weights, size_t count)
{
    double before = 0, behind = 0;
    for (size_t i = 0; i < count; i++) {
        if (key[i].v[0] != 0 || key[i].v[1] != 0 || key[i].v[2] != 0) {
            before += look_luma(key[i]) * weights[i];
            behind += look_luma(fill[i]) * weights[i];
        }
    }
    NEED(behind > 0, "suns and lamps reach no surface that also has light of sky or bounce");
    return before / behind;
}

double look_beam(double cosine, double inner, double outer)
{
    if (cosine >= inner) {
        return 1;
    }
    if (cosine <= outer) {
        return 0;
    }
    double part = (cosine - outer) / (inner - outer);
    return part * part * (3 - 2 * part);
}
