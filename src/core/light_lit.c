/* What one place of a level gets from its suns and lamps. */
#include <math.h>
#include <stdlib.h>

#include "core/collision.h"
#include "core/light_layers.h"
#include "core/light_look.h"
#include "core/number.h"

enum { CORNERS = 4, DISC = 3, SIGHTS = 14, CONE = 9 };
static const double FAR = 1e30;
static const double BACKS = 0.25;             /* a place that sees more backs than this share lies in a wall */
static const double HELD = 4, FREE = 8;       /* metres to a surface that holds a soft lamp off in full, and from which on it no longer does */
static const double THROUGH = 0.35;           /* the share of a soft lamp that comes round a near surface */
static const double BESIDE = 3;               /* metres to look beside a floor for the open air that tells a floating deck from a ceiling */
static const double RADIANS = 0.017453292519943295;

/* The corners of a lamp, times the root of a third. */
static const Vec BALL[CORNERS] = {{{1, 1, 1}}, {{1, -1, -1}}, {{-1, 1, -1}}, {{-1, -1, 1}}};
/* Places on the disc of a sun, and one more in its middle. */
static const double SUN_RAYS[DISC][2] = {{0.5, 0}, {-0.25, 0.433}, {-0.25, -0.433}};
static const Vec WAYS[SIGHTS] = {{{1, 0, 0}},   {{-1, 0, 0}}, {{0, 1, 0}},   {{0, -1, 0}}, {{0, 0, 1}},  {{0, 0, -1}}, {{-1, -1, -1}},
                                 {{-1, -1, 1}}, {{-1, 1, -1}}, {{-1, 1, 1}}, {{1, -1, -1}}, {{1, -1, 1}}, {{1, 1, -1}}, {{1, 1, 1}}};
static const Vec UPWARDS[CONE] = {{{0, 1, 0}},       {{0.25, 1, 0}},      {{-0.25, 1, 0}},      {{0, 1, 0.25}},     {{0, 1, -0.25}},
                                  {{0.18, 1, 0.18}}, {{-0.18, 1, 0.18}}, {{-0.18, 1, -0.18}}, {{0.18, 1, -0.18}}};

/* A plane by its normal and its distance, in thousandths. */
typedef struct {
    long key[4];
    size_t face;
} Plane;

static int by_plane(const void *a, const void *b)
{
    const Plane *x = a, *y = b;
    for (int k = 0; k < 4; k++) {
        if (x->key[k] != y->key[k]) {
            return x->key[k] < y->key[k] ? -1 : 1;
        }
    }
    return 0;
}

static bool *thin_faces(const SceneFaces *faces)
{
    bool *out = mem(faces->count, sizeof *out);
    Plane *planes = mem(faces->count, sizeof *planes);
    size_t count = 0;
    for (size_t i = 0; i < faces->count; i++) {
        const Vec *corner = faces->items[i].corner;
        Vec normal = unit_vec(triangle_normal(corner));
        if (normal.v[0] == 0 && normal.v[1] == 0 && normal.v[2] == 0) {
            continue;
        }
        Plane *plane = &planes[count++];
        plane->face = i;
        for (int k = 0; k < 3; k++) {
            plane->key[k] = whole(1000 * normal.v[k]);
        }
        plane->key[3] = whole(1000 * vec_dot(normal, corner[0]));
    }
    qsort(planes, count, sizeof *planes, by_plane);
    for (size_t i = 0; i < count; i++) {
        const long *key = planes[i].key;
        Plane other = {.key = {-key[0], -key[1], -key[2], -key[3]}};
        out[planes[i].face] = bsearch(&other, planes, count, sizeof *planes, by_plane) != nullptr;
    }
    return out;
}

Lit lit_open(const Scene *scene, const LightProfile *profile)
{
    Lit out = {.scene = scene, .profile = profile, .charts = charts_make(&scene->faces, profile->density), .tracer = tracer_open(scene),
               .directions = hemisphere(profile->rays), .thin = thin_faces(&scene->faces)};
    Vec *glow = mem(scene->material_count, sizeof *glow);
    for (size_t g = 0; g < profile->glow_count; g++) {
        size_t shown = 0;
        for (size_t i = 0; i < scene->material_count; i++) {
            if (scene->materials[i].image && !strcmp(scene->materials[i].image, profile->glows[g].texture)) {
                glow[i] = profile->glows[g].colour;
                shown++;
            }
        }
        NEED(shown, "the level draws no %s", profile->glows[g].texture);
    }
    out.glow = glow;
    size_t made = 0;
    for (unsigned index = 1; made < SPREAD; index++) {
        Vec at = {{2 * halton(index, 2) - 1, 2 * halton(index, 3) - 1, 2 * halton(index, 5) - 1}};
        double square = vec_dot(at, at);
        if (square > 0 && square <= 1) {
            out.ball[made++] = at;
        }
    }
    for (int n = 0; n < AROUND; n++) { /* along the sides of a square */
        double place = 4.0 * n / AROUND, part = place - floor(place);
        const Vec sides[4] = {{{1, 0, 2 * part - 1}}, {{1 - 2 * part, 0, 1}}, {{-1, 0, 1 - 2 * part}}, {{2 * part - 1, 0, -1}}};
        out.ring[n] = vec_scaled(unit_vec(sides[(int)place]), BESIDE);
    }
    return out;
}

static double facing(const Lit *lit, const Hit *hit, Vec way)
{
    return vec_dot(way, triangle_normal(lit->scene->faces.items[hit->face].corner));
}

bool lit_inside(const Lit *lit, Vec place)
{
    int backs = 0;
    for (size_t i = 0; i < SIGHTS && backs <= BACKS * SIGHTS; i++) {
        Hit hit;
        backs += tracer_hit(lit->tracer, place, WAYS[i], FAR, &hit) && !lit->thin[hit.face] && facing(lit, &hit, WAYS[i]) > 0;
    }
    return backs > BACKS * SIGHTS;
}

/* What a sun gives to a place without walls, with its cosine, and the share that the walls let through: rays to the middle of its disc and
 * around it. A ray from behind the wall, whose own normal is flat, is blocked: a rounded normal leans over the rim and would let it in.
 * Where only the rounded normal looks away the share is still that of the walls: the game weighs it with an angle of its own, and a zero
 * there would show as a shadow that nothing throws. */
static Reach sun_reach(const Lit *lit, const Sun *sun, Vec place, Vec normal, Vec flat)
{
    Vec toward = vec_scaled(sun->direction, -1), axes[2];
    double cosine = vec_dot(toward, normal), wide = tan(sun->angle / 2 * RADIANS);
    if (cosine <= 0 && vec_dot(toward, flat) <= 0) {
        return (Reach){0};
    }
    turned_axes(toward, 0, axes);
    int rays = wide != 0 ? DISC + 1 : 1, open = 0;
    for (int i = 0; i < rays; i++) {
        Vec way = i ? along_axes(axes, toward, wide * SUN_RAYS[i - 1][0], wide * SUN_RAYS[i - 1][1], 1) : toward;
        open += vec_dot(way, flat) > 0 && !tracer_blocked(lit->tracer, place, way, FAR);
    }
    return (Reach){.share = fmax(cosine, 0), .open = (double)open / rays};
}

/* The share of a soft lamp that comes past a surface at a distance in metres. */
static double past(double distance)
{
    double part = fmin(1, fmax(0, (distance - HELD) / (FREE - HELD)));
    return THROUGH + (1 - THROUGH) * part * part * (3 - 2 * part);
}

/* The share of a lamp without a hard shadow that near surfaces let through. */
static double soft_share(const Lit *lit, Vec way, double radius, Vec place, Vec flat)
{
    double all = 0, open = 0;
    for (size_t i = 0; i < SPREAD; i++) {
        Vec ray = vec_add(way, vec_scaled(lit->ball[i], radius));
        double cosine = vec_dot(ray, flat);
        if (cosine <= 0) {
            continue;
        }
        double length = sqrt(vec_dot(ray, ray));
        Hit hit;
        all += cosine / length;
        open += cosine / length * (tracer_hit(lit->tracer, place, ray, fmin(1, FREE / length), &hit) ? past(hit.distance * length) : 1);
    }
    return all > 0 ? open / all : 1;
}

/* What a lamp gives to a place without walls, before its colour, and the share that the walls let through: four rays to its corners, each
 * with its cosine. The wall itself blocks what lies behind it, as for a sun. A rounded normal that looks away from the whole lamp leaves
 * the share of the walls to the cosines of the wall itself. */
static Reach lamp_reach(const Lit *lit, const Lamp *lamp, Vec place, Vec normal, Vec flat)
{
    Vec way = vec_minus(lamp->at, place), rays[CORNERS];
    double square = vec_dot(way, way), range = lamp->range * lamp->range;
    if (square >= range) {
        return (Reach){0};
    }
    double fade = square / range, left = 1 - fade * fade, strength = lamp->intensity * (left * left) / (square + lamp->radius * lamp->radius);
    if (lamp->spot && square > 0) {
        strength *= look_beam(-vec_dot(way, lamp->direction) / sqrt(square), lamp->inner, lamp->outer);
    }
    if (strength == 0) {
        return (Reach){0};
    }
    double size = lamp->radius * pow(3, -0.5), all = 0, open = 0;
    bool away = true;
    for (size_t i = 0; i < CORNERS; i++) {
        rays[i] = vec_add(way, vec_scaled(BALL[i], size));
        away = away && vec_dot(rays[i], normal) <= 0;
    }
    for (size_t i = 0; i < CORNERS; i++) {
        double cosine = vec_dot(rays[i], away ? flat : normal);
        if (cosine <= 0) {
            continue;
        }
        cosine /= sqrt(vec_dot(rays[i], rays[i]));
        all += cosine;
        if (lamp->shadow && vec_dot(rays[i], flat) > 0 && !tracer_blocked(lit->tracer, place, rays[i], 1)) {
            open += cosine;
        }
    }
    if (all <= 0) {
        return (Reach){0};
    }
    return (Reach){.share = away ? 0 : strength * all / CORNERS,
                   .open = lamp->shadow ? open / all : soft_share(lit, way, lamp->radius, place, flat)};
}

double lit_cover(const Lit *lit, Vec place)
{
    double near = 0;
    for (size_t i = 0; i < CONE; i++) {
        Hit hit;
        near += tracer_hit(lit->tracer, place, UPWARDS[i], FREE, &hit) ? (1 - past(hit.distance)) / (1 - THROUGH) : 0;
    }
    if (near == 0) {
        return 0;
    }
    static const Vec up = {{0, 1, 0}};
    Vec low = vec_add(place, (Vec){{0, 0.2, 0}});
    int free = 0;
    for (size_t i = 0; i < AROUND; i++) {
        free += !tracer_blocked(lit->tracer, low, lit->ring[i], 1) && !tracer_blocked(lit->tracer, vec_add(low, lit->ring[i]), up, FREE);
    }
    return near / CONE * fmin(1, 4.0 * free / AROUND);
}

static void add_light(Vec *sum, const Reach *reach, Vec colour) { *sum = vec_add(*sum, vec_scaled(colour, reach->share * reach->open)); }

Direct lit_direct(const Lit *lit, Vec place, Vec normal, Vec flat, Vec glow, Reaches *reached)
{
    const LightProfile *profile = lit->profile;
    Direct out = {.lamps = glow};
    for (size_t i = 0; i < profile->sun_count + profile->lamp_count; i++) {
        const Lamp *lamp = i < profile->sun_count ? nullptr : &profile->lamps[i - profile->sun_count];
        Reach reach = lamp ? lamp_reach(lit, lamp, place, normal, flat) : sun_reach(lit, &profile->suns[i], place, normal, flat);
        if (reach.share == 0 && reach.open == 0) {
            continue;
        }
        reach.light = i;
        PUSH(reached, reach);
        add_light(!lamp ? &out.suns : lamp->live ? &out.live : &out.lamps, &reach, lamp ? lamp->colour : profile->suns[i].colour);
    }
    return out;
}
