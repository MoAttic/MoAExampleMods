#include "core/normalization.h"

#include "core/assets.h"
#include "core/schema.h"

static const char *const MODELS[] = {"figure", "view_model", "held", "pickup"};

/* A schema has no form for a number that may be null, so that is checked here. */
static void number_or_null(const Json *value, const char *id, const char *key)
{
    NEED(value->kind == JSON_NULL || (json_is_number(value) && json_number(value) > 0), "%s of %s is neither null nor above 0", key, id);
}

void normalization_check(const Json *file)
{
    schema_check(file, schema_load("modinstaller.normalization/1"), "normalization");
    const Json *games = json_get(file, "games");
    for (size_t i = 0; i < games->count; i++) {
        const char *id = json_get_text(games->items[i], "id");
        NEED(normalization_game(file, id) == games->items[i], "the normalization lists %s twice", id);
        number_or_null(json_get(games->items[i], "player_collision_radius"), id, "player_collision_radius");
        number_or_null(json_get(games->items[i], "splash_radius_scale"), id, "splash_radius_scale");
        for (size_t k = 0; k < COUNT(MODELS); k++) {
            number_or_null(json_get(json_get(games->items[i], "draw_scale"), MODELS[k]), id, MODELS[k]);
        }
    }
}

const Json *normalization(void)
{
    const Json *out = asset_json("catalogs/normalization.json");
    normalization_check(out);
    return out;
}

const Json *normalization_game(const Json *file, const char *id)
{
    const Json *games = json_get(file, "games");
    size_t i = 0;
    while (i < games->count && strcmp(json_get_text(games->items[i], "id"), id) != 0) {
        i++;
    }
    NEED(i < games->count, "the normalization has no game %s", id);
    return games->items[i];
}

double normalization_unit(const Json *file, const char *id)
{
    const Json *radius = json_get(normalization_game(file, id), "player_collision_radius");
    NEED(radius->kind != JSON_NULL, "nobody read the player radius of %s", id);
    return json_get_number(file, "player_radius_metres") / json_number(radius);
}

double normalization_level_unit(const Json *file, const char *id)
{
    return normalization_unit(file, id) * json_get_number(normalization_game(file, id), "world_gain");
}

double normalization_splash_radius(const Json *file, const char *id, int stored)
{
    const Json *scale = json_get(normalization_game(file, id), "splash_radius_scale");
    NEED(scale->kind != JSON_NULL, "nobody read the splash radius scale of %s", id);
    return stored * json_number(scale) * normalization_unit(file, id);
}

double normalization_draw_scale(const Json *file, const char *id, const char *model)
{
    const Json *scale = json_get(json_get(normalization_game(file, id), "draw_scale"), model);
    NEED(scale->kind != JSON_NULL, "nobody read the draw scale %s of %s", model, id);
    return json_number(scale);
}
