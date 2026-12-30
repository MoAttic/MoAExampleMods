#include "core/normalization.h"

#include "core/assets.h"
#include "core/schema.h"

/* The numbers that may be null. A schema has no form for them, so they are checked here. */
static const struct {
    const char *group, *key;
} NUMBERS[] = {
    {"draw_scale", "figure"},    {"draw_scale", "view_model"},      {"draw_scale", "held"},
    {"draw_scale", "pickup"},    {"authentic_light", "near_plane"}, {"authentic_light", "fog_last_start"},
    {"sound", "sample_rate"},    {"sound", "full_volume"},          {"sound", "hearing_range"},
    {"combat", "player_health"}, {"combat", "splash_radius_scale"}, {"body", "player_height"},
    {"body", "player_radius"},   {"motion", "effect_ticks"},        {"motion", "pickup_spin"},
};
/* Metres of the hero of any game. A unit outside of it was read wrong. */
static const double SHORTEST = 1.7, TALLEST = 1.9;

static void number_or_null(const Json *value, const char *id, const char *key)
{
    NEED(value->kind == JSON_NULL || (json_is_number(value) && json_number(value) > 0), "%s of %s is neither null nor above 0", key, id);
}

void normalization_check(const Json *file)
{
    schema_check(file, schema_load("modinstaller.normalization/1"), "normalization");
    const Json *games = json_get(file, "games");
    for (size_t i = 0; i < games->count; i++) {
        const Json *game = games->items[i], *height = json_get(json_get(game, "body"), "player_height");
        const char *id = json_get_text(game, "id");
        NEED(normalization_game(file, id) == game, "the normalization lists %s twice", id);
        for (size_t k = 0; k < COUNT(NUMBERS); k++) {
            number_or_null(json_get(json_get(game, NUMBERS[k].group), NUMBERS[k].key), id, NUMBERS[k].key);
        }
        if (height->kind != JSON_NULL) {
            double metres = json_number(height) * normalization_unit(file, id);
            NEED(SHORTEST <= metres && metres <= TALLEST, "the hero of %s stands %.2f m tall", id, metres);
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

double normalization_fact(const Json *file, const char *id, const char *group, const char *key)
{
    const Json *value = json_get(json_get(normalization_game(file, id), group), key);
    NEED(value->kind != JSON_NULL, "nobody read the %s of %s", key, id);
    return json_number(value);
}

double normalization_unit(const Json *file, const char *id) { return json_get_number(normalization_game(file, id), "metres_per_unit"); }

double normalization_level_unit(const Json *file, const char *id)
{
    return normalization_unit(file, id) * json_get_number(normalization_game(file, id), "world_gain");
}

double normalization_splash_radius(const Json *file, const char *id, int stored)
{
    return stored * normalization_fact(file, id, "combat", "splash_radius_scale") * normalization_unit(file, id);
}

double normalization_damage(const Json *file, const char *id, double hurt)
{
    return hurt * json_get_number(file, "player_health") / normalization_fact(file, id, "combat", "player_health");
}
