/* The facts of the second game that the decomp catalog holds: catalogs/turok2.json (modinstaller.turok2-catalog/1), an extract
 * of the catalog of MoAttic/Turok2Decomp. It holds no coordinate, so of a level path only the count stands here.
 *
 * The fighters and weapons of a pack come from it. The bosses, the joint damage scales and the shared voice lines are read and checked,
 * and no pack field holds them. No fighter has a pain or death line of its own.
 *
 * Seven weapons have no decoded damage, the numbers 6, 7, 13, 21, 22, 23 and 25: the code of the cartridge does it. Their damage in a
 * pack is what a person tuned, and nothing here stands for the cartridge. */
#include "core/assets.h"
#include "core/schema.h"
#include "games/turok2/turok2.h"

void turok2_catalog_check(const Json *catalog, const char *sha256)
{
    const Json *schema = json_find(catalog, "schema");
    NEED(schema && schema->kind == JSON_TEXT && !strcmp(schema->text, "modinstaller.turok2-catalog/1"),
         "the catalog of Turok 2 is not modinstaller.turok2-catalog/1");
    schema_check(catalog, schema_load("modinstaller.turok2-catalog/1"), "catalog");
    NEED(!strcmp(json_get_text(catalog, "rom_sha256"), sha256), "the catalog of Turok 2 was made for another cartridge");
    const Json *characters = json_get(catalog, "characters"), *weapons = json_get(catalog, "weapons");
    for (size_t i = 0; i < characters->count; i++) {
        NEED(json_get_int(characters->items[i], "character_number") == (int64_t)i, "the catalog lists the fighter %zu out of place", i);
    }
    for (size_t i = 0; i < weapons->count; i++) {
        NEED(json_get_int(weapons->items[i], "number") == (int64_t)i, "the catalog lists the weapon %zu out of place", i);
    }
    const Json *bosses = json_get(catalog, "bosses");
    for (size_t i = 0; i < bosses->count; i++) {
        const Json *phases = json_get(bosses->items[i], "phases"), *weak = json_get(bosses->items[i], "weak_points");
        for (size_t k = 0; k < phases->count; k++) {
            NEED(json_get_int(phases->items[k], "phase") == (int64_t)k + 1, "the boss %s skips a phase",
                 json_get_text(bosses->items[i], "name"));
        }
        for (size_t k = 0; k < weak->count; k++) {
            const Json *in = json_get(weak->items[k], "phases");
            for (size_t n = 0; n < in->count; n++) {
                NEED(in->items[n]->whole <= (int64_t)phases->count, "a weak point of %s names a phase that the boss lacks",
                     json_get_text(bosses->items[i], "name"));
            }
        }
    }
}

const Json *turok2_catalog(const char *sha256)
{
    const Json *out = asset_json("catalogs/turok2.json");
    turok2_catalog_check(out, sha256);
    return out;
}

void turok2_catalog_arena(const Json *catalog, size_t archive)
{
    const Json *arenas = json_get(catalog, "arenas");
    for (size_t i = 0; i < arenas->count; i++) {
        const Json *row = arenas->items[i];
        if (json_get_int(row, "level") == (int64_t)archive && !strcmp(json_get_text(row, "group"), "multiplayer")) {
            NEED(!json_get_int(row, "nav_paths"), "the arena %zu holds a path, which no converter reads", archive);
            return;
        }
    }
    fail("the catalog names no match arena %zu", archive);
}
