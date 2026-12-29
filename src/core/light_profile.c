#include "core/light_profile.h"

#include <math.h>

#include "core/light_rig.h"
#include "core/schema.h"

static const double DEGREE = 0.017453292519943295; /* pi / 180 */

static Vec vec_of(const Json *object, const char *key)
{
    Vec out;
    json_numbers(json_get(object, key), out.v, 3);
    return out;
}

/* A colour lies from 0 to 1 and is not black. */
static Vec colour_of(const Json *light, const char *name)
{
    Vec out = vec_of(light, "color");
    double least = fmin(out.v[0], fmin(out.v[1], out.v[2])), most = fmax(out.v[0], fmax(out.v[1], out.v[2]));
    NEED(least >= 0 && most > 0 && most <= 1, "%s: a colour lies from 0 to 1 and is not black", name);
    return out;
}

static Vec direction_of(const Json *light, const char *name)
{
    Vec out = vec_of(light, "direction");
    double length = vec_length(out);
    NEED(length > 0.999 && length < 1.001, "%s: the direction has the length %.4f and not 1", name, length);
    return out;
}

static Vec weak_light(const Json *scene, const char *name)
{
    const Json *light = json_get(scene, name);
    return vec_scaled(colour_of(light, name), json_get_number(light, "intensity"));
}

static void add_suns(LightProfile *out, const Json *suns)
{
    for (size_t i = 0; i < suns->count; i++) {
        const Json *row = suns->items[i];
        const char *name = json_get_text(row, "name");
        Vec colour = vec_scaled(colour_of(row, name), json_get_number(row, "intensity"));
        out->suns[out->sun_count++] = (Sun){name, colour, direction_of(row, name), json_get_number(row, "angle")};
    }
}

static Vec lamp_place(const Json *at, const char *name, const Json *level)
{
    bool origin = !strcmp(json_get_text(at, "list"), "level");
    NEED(origin == !level && (level || !json_get_int(at, "number")),
         "%s: a level that the game imports itself places its lamps from level 0, and any other from a list of its level", name);
    return level ? seed_place(level, at) : vec_of(at, "move");
}

static void add_lamps(LightProfile *out, const Json *rows, bool spot, const Json *level)
{
    for (size_t i = 0; i < rows->count; i++) {
        const Json *row = rows->items[i];
        const char *name = json_get_text(row, "name");
        NEED(out->lamp_count < LAMPS, "a level has at most %d lamps", LAMPS);
        Lamp *lamp = &out->lamps[out->lamp_count++];
        *lamp = (Lamp){.name = name, .at = lamp_place(json_get(row, "at"), name, level), .colour = colour_of(row, name),
                       .intensity = json_get_number(row, "intensity"), .radius = json_get_number(row, "radius"),
                       .range = json_get_number(row, "range"), .shadow = json_get(row, "shadow")->truth,
                       .live = json_get(row, "live")->truth, .spot = spot};
        NEED(lamp->radius < lamp->range, "%s: the radius is not below the range", name);
        NEED(!lamp->live || !level, "%s: the game can not place a live lamp from a list of a level", name);
        if (spot) {
            double inner = json_get_number(row, "inner"), outer = json_get_number(row, "outer");
            NEED(inner < outer, "%s: the inner cone is not inside the outer one", name);
            lamp->direction = direction_of(row, name);
            lamp->inner = cos(inner * DEGREE);
            lamp->outer = cos(outer * DEGREE);
        }
    }
}

static void add_glows(LightProfile *out, const Json *glows)
{
    for (size_t i = 0; i < glows->count; i++) {
        const Json *row = glows->items[i];
        const char *texture = json_get_text(row, "texture");
        for (size_t k = 0; k < out->glow_count; k++) {
            NEED(strcmp(out->glows[k].texture, texture) != 0, "%s glows twice", texture);
        }
        out->glows[out->glow_count++] = (Glow){texture, vec_scaled(colour_of(row, texture), json_get_number(row, "intensity"))};
    }
}

static void check_names(const LightProfile *profile)
{
    const char *names[SUNS + LAMPS];
    size_t count = 0, live = 0;
    for (size_t i = 0; i < profile->sun_count; i++) {
        names[count++] = profile->suns[i].name;
    }
    for (size_t i = 0; i < profile->lamp_count; i++) {
        names[count++] = profile->lamps[i].name;
        live += profile->lamps[i].live;
    }
    for (size_t i = 0; i < count; i++) {
        NEED(text_index(names, i, names[i]) < 0, "two lights have the name %s", names[i]);
    }
    NEED(count || profile->glow_count, "nothing gives light");
    NEED(live <= LIVE, "a level has at most %d live lamps", LIVE);
}

static void set_look(LightProfile *out, const Json *look)
{
    const Json *floor = json_get(look, "floor"), *ratio = json_get(look, "key_to_fill"), *original = json_find(look, "original");
    out->percentile = json_get_number(floor, "percentile");
    out->match = json_get_number(floor, "match");
    out->ceiling = json_get_number(look, "ceiling");
    out->least_ratio = json_get_number(ratio, "least");
    out->most_ratio = json_get_number(ratio, "most");
    NEED(out->least_ratio < out->most_ratio, "key_to_fill: least is not below most");
    out->keeps = original != nullptr;
    if (original) {
        out->keeping = (Keeping){json_get_number(original, "least"), json_get_number(original, "dark"), json_get_number(original, "most"),
                                 json_get_number(original, "mean")};
    }
}

LightProfile light_profile_read(const Json *value, const char *name, const Json *level)
{
    schema_check(value, schema_load("motech.light-profile/1"), name);
    NEED(!strcmp(json_get_text(value, "level"), name), "the light profile of %s names %s", name, json_get_text(value, "level"));
    const Json *scene = json_get(value, "scene"), *sky = json_get(scene, "sky"), *baked = json_get(value, "baked");
    LightProfile out = {.sky = weak_light(scene, "sky"), .ground = weak_light(scene, "ground"), .reach = json_get_number(sky, "reach"),
                        .contact = json_get_number(sky, "contact"), .density = json_get_number(baked, "texels_per_metre"),
                        .rays = (size_t)json_get_int(baked, "rays"), .bounces = (size_t)json_get_int(baked, "bounces")};
    /* The game alone draws these two, and a profile that it would refuse is refused here. */
    (void)weak_light(scene, "shadow_tint");
    (void)weak_light(scene, "rim");
    (void)direction_of(json_get(scene, "rim"), "rim");
    add_suns(&out, json_get(scene, "suns"));
    add_lamps(&out, json_get(scene, "points"), false, level);
    add_lamps(&out, json_get(scene, "spots"), true, level);
    add_glows(&out, json_get(scene, "glows"));
    check_names(&out);
    set_look(&out, json_get(value, "look"));
    return out;
}

Bytes light_profile_write(const Json *value)
{
    Json *out = json_copy(value), *look = json_copy(json_get(value, "look"));
    json_drop(look, "original");
    json_set(out, "look", look);
    return json_write(out, false);
}
