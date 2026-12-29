#include "core/light_rig.h"

#include <math.h>

#include "core/number.h"
#include "core/schema.h"
#include "core/sight.h"

static const double DEEPEST = 30; /* metres below a lamp in which it must find floor */
static const double SAMPLES[] = {0, 0.5}; /* the parts of each leg at which the view must be free, besides the key at its end */

LevelFiles level_files(const Pack *pack, const Overlay *overlay)
{
    const char *base = text("%.*s", (int)(strrchr(overlay->to, '/') - overlay->to), overlay->to);
    return (LevelFiles){base, pack_json(pack, text("%s/level.json", base)), pack_bytes(pack, text("%s/collision.bin", base))};
}

Vec seed_place(const Json *level, const Json *seed)
{
    const char *name = json_get_text(seed, "list");
    size_t number = (size_t)json_get_int(seed, "number");
    bool nav = !strcmp(name, "nav");
    const Json *rows = nav ? json_get(json_get(level, "nav"), "points") : json_get(level, name), *move = json_find(seed, "move");
    NEED(number < rows->count, "the level has %zu %s and no number %zu", rows->count, name, number);
    Vec at, by = {0};
    json_numbers(nav ? rows->items[number] : json_get(rows->items[number], "position"), at.v, 3);
    if (move) {
        json_numbers(move, by.v, 3);
    }
    return vec_add(at, by);
}

static Vec place_of(const Json *level, const Json *seed)
{
    Vec at = seed_place(level, seed);
    return (Vec){{rounded(at.v[0], 3), rounded(at.v[1], 3), rounded(at.v[2], 3)}};
}

static Json *unit_direction(Vec way)
{
    double length = vec_length(way);
    NEED(length > 0, "a sun has no direction");
    return json_floats((double[]){rounded(way.v[0] / length, 5), rounded(way.v[1] / length, 5), rounded(way.v[2] / length, 5)}, 3);
}

Json *byte_colour(Bytes bytes, size_t at)
{
    double out[3];
    for (size_t k = 0; k < 3; k++) {
        out[k] = rounded(u8(bytes, at + k) / 255.0, 4);
    }
    return json_floats(out, 3);
}

Json *authentic_rig(Json *ambient, Json *colour, Vec travel)
{
    double squares[] = {travel.v[0] * travel.v[0], travel.v[1] * travel.v[1], travel.v[2] * travel.v[2]};
    double length = pow(total(squares, 3), 0.5);
    NEED(length > 0, "the light of the level has no direction");
    double way[3];
    for (int k = 0; k < 3; k++) {
        way[k] = rounded(travel.v[k] / length, 5);
    }
    Json *lights = json_list();
    json_push(lights, JSON_NEW({"type", json_text("directional")}, {"color", colour}, {"intensity", json_int(1)},
                               {"shadow", json_bool(false)}, {"direction", json_floats(way, 3)}));
    return JSON_NEW({"ambient", ambient}, {"lights", lights});
}

static Json *sun_of(const Json *sun, bool shadow)
{
    Vec way;
    json_numbers(json_get(sun, "direction"), way.v, 3);
    return JSON_NEW({"type", json_text("directional")}, {"color", json_get(sun, "color")}, {"intensity", json_get(sun, "intensity")},
                    {"shadow", json_bool(shadow)}, {"direction", unit_direction(way)});
}

static Json *point_of(Vec at, const Json *light, const Triangles *floor, bool shadow)
{
    NEED(sight_blocked(floor, at, (Vec){{at.v[0], at.v[1] - DEEPEST, at.v[2]}}), "the lamp at %g, %g, %g has no floor below it",
         at.v[0], at.v[1], at.v[2]);
    return JSON_NEW({"type", json_text("point")}, {"color", json_get(light, "color")}, {"intensity", json_get(light, "intensity")},
                    {"range", json_get(light, "range")}, {"shadow", json_bool(shadow)}, {"position", json_floats(at.v, 3)});
}

/* The middle of the wet triangle that lies nearest to the middle of the water of one height. */
static Vec water_middle(const Triangles *mesh, const Json *surfaces, double height)
{
    Doubles xs = {0}, zs = {0};
    for (size_t i = 0; i < mesh->count; i++) {
        const Json *level = json_find(surfaces->items[mesh->items[i].surface], "water_y");
        const Vec *c = mesh->items[i].corner;
        if (level && json_number(level) == height) {
            PUSH(&xs, (c[0].v[0] + c[1].v[0] + c[2].v[0]) / 3);
            PUSH(&zs, (c[0].v[2] + c[1].v[2] + c[2].v[2]) / 3);
        }
    }
    double x = total(xs.items, xs.count) / (double)xs.count, z = total(zs.items, zs.count) / (double)zs.count, least = INFINITY;
    Vec out = {0};
    for (size_t i = 0; i < xs.count; i++) {
        double apart = length_of((double[]){xs.items[i] - x, zs.items[i] - z}, 2);
        if (apart < least) {
            least = apart;
            out = (Vec){{xs.items[i], height, zs.items[i]}};
        }
    }
    return out;
}

/* The heights of the water of a level that some triangle lies under, from low to high. */
static Doubles water_heights(const Triangles *mesh, const Json *surfaces)
{
    Doubles out = {0};
    for (size_t i = 0; i < mesh->count; i++) {
        NEED((size_t)mesh->items[i].surface < surfaces->count, "a triangle names no surface of the level");
        const Json *level = json_find(surfaces->items[mesh->items[i].surface], "water_y");
        double height = level ? json_number(level) : 0;
        size_t at = 0;
        while (at < out.count && out.items[at] < height) {
            at++;
        }
        if (level && (at == out.count || out.items[at] != height)) {
            PUSH(&out, height);
            memmove(out.items + at + 1, out.items + at, (out.count - 1 - at) * sizeof *out.items);
            out.items[at] = height;
        }
    }
    return out;
}

Json *light_rig_add(Pack *pack, const LevelFiles *files, const Json *dynamic, Json *authentic, Json *atmosphere, Json *sources)
{
    schema_check(dynamic, schema_load("modinstaller.light-dynamic/1"), "dynamic");
    const Json *lamps = json_get(dynamic, "lamps"), *water = json_get(dynamic, "water"), *seeds = json_get(lamps, "at");
    const Json *surfaces = json_get(files->level, "surfaces");
    Soup soup = collision_read(files->collision);
    Triangles mesh = soup_triangles(&soup);
    Json *lights = json_list();
    json_push(lights, sun_of(json_get(dynamic, "sun"), true));
    json_push(lights, sun_of(json_get(dynamic, "fill"), false));
    for (size_t i = 0; i < seeds->count; i++) {
        json_push(lights, point_of(place_of(files->level, seeds->items[i]), lamps, &mesh, json_get(lamps, "shadow")->truth));
    }
    Doubles heights = water_heights(&mesh, surfaces);
    NEED(!heights.count || json_find(atmosphere, "underwater"), "the level has water, and its mood has no underwater fog");
    for (size_t i = 0; i < heights.count; i++) {
        Vec at = water_middle(&mesh, surfaces, heights.items[i]);
        Vec over = {{rounded(at.v[0], 3), rounded(at.v[1] + json_get_number(water, "height"), 3), rounded(at.v[2], 3)}};
        json_push(lights, point_of(over, water, &mesh, false));
    }
    Json *rigs = JSON_NEW({"schema", json_text("motech.lights/1")}, {"authentic", authentic},
                          {"dynamic", JSON_NEW({"ambient", json_get(dynamic, "ambient")}, {"lights", lights})});
    json_set(atmosphere, "schema", json_text("motech.atmosphere/1"));
    pack_add(pack, text("%s/lights.json", files->base), json_write(rigs, false), sources);
    pack_add(pack, text("%s/atmosphere.json", files->base), json_write(atmosphere, false), sources);
    return rigs;
}

typedef struct {
    double seconds;
    Vec at, target;
    bool cut;
} Key;

static Vec part_way(Vec a, Vec b, double part)
{
    return (Vec){{a.v[0] + (b.v[0] - a.v[0]) * part, a.v[1] + (b.v[1] - a.v[1]) * part, a.v[2] + (b.v[2] - a.v[2]) * part}};
}

/* The camera flies through one shot, so every leg and view of it must be free. */
static void check_shot(const Triangles *solid, const Key *keys, size_t count)
{
    NEED(count >= 2, "the shot at second %g has one key and needs two", keys[0].seconds);
    for (size_t i = 0; i + 1 < count; i++) {
        const Key *a = &keys[i], *b = &keys[i + 1];
        NEED(!sight_blocked(solid, a->at, b->at), "the leg from second %g crosses the level", a->seconds);
        for (size_t s = 0; s < COUNT(SAMPLES); s++) {
            NEED(!sight_blocked(solid, part_way(a->at, b->at, SAMPLES[s]), part_way(a->target, b->target, SAMPLES[s])),
                 "the view is blocked %g into the leg from second %g", SAMPLES[s], a->seconds);
        }
    }
    NEED(!sight_blocked(solid, keys[count - 1].at, keys[count - 1].target), "the view of the key at second %g is blocked",
         keys[count - 1].seconds);
}

void camera_tour_apply(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file);
    schema_check(spec, schema_load("modinstaller.camera-seeds/1"), overlay->file);
    LevelFiles files = level_files(pack, overlay);
    const Json *seeds = json_get(spec, "keys");
    Key *keys = mem(seeds->count, sizeof *keys);
    Json *out = json_list();
    for (size_t i = 0; i < seeds->count; i++) {
        const Json *seed = seeds->items[i];
        keys[i] = (Key){json_get_number(seed, "seconds"), place_of(files.level, json_get(seed, "position")),
                        place_of(files.level, json_get(seed, "target")), json_find(seed, "cut") != nullptr};
        double before = i ? keys[i - 1].seconds : 0;
        NEED(i || (keys[i].seconds == 0 && !keys[i].cut), "the tour must start at 0 seconds and without a cut");
        NEED(!i || (keys[i].cut ? keys[i].seconds == before : keys[i].seconds > before),
             "the tour does not go forward at second %g, or its cut does not keep the second %g", keys[i].seconds, before);
        Json *row = JSON_NEW({"seconds", json_get(seed, "seconds")}, {"position", json_floats(keys[i].at.v, 3)},
                             {"target", json_floats(keys[i].target.v, 3)});
        if (keys[i].cut) {
            json_set(row, "cut", json_bool(true));
        }
        json_push(out, row);
    }
    Soup soup = collision_read(files.collision);
    Triangles solid = soup_triangles(&soup);
    sight_add_drawn(&solid, pack_bytes(pack, text("%s/level.glb", files.base)));
    for (size_t start = 0, end; start < seeds->count; start = end) {
        for (end = start + 1; end < seeds->count && !keys[end].cut; end++) {
        }
        check_shot(&solid, keys + start, end - start);
    }
    pack_add_from(pack, text("%s/camera-tour.json", files.base),
                  json_write(JSON_NEW({"schema", json_text("motech.camera-tour/1")}, {"loop", json_bool(true)}, {"keys", out}), false),
                  overlay->row);
}
