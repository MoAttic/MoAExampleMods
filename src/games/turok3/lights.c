/* The light of the Turok 3 arena.
 *
 * The authentic values are read from the user's cartridge, so none is tracked. All of it was read from the game's own code and holds for
 * Turok 3 only. A 136 byte region record holds the fog colour at byte 0, the colour under water at byte 4, the depth at which fog starts at
 * byte 8 and under water at byte 12, and the far plane at byte 16 and under water at byte 24. The words at bytes 20 and 28 are the field of
 * view. Fog ends at depth 1000 of the screen and never starts after 995. The near plane is 16 units. The screen is cleared with the fog
 * colour. A static light block of the program holds the grey ambient colour, the colour of one directional light and the direction towards
 * that light. The program animates the block for an effect only, so the stored values are the normal light. The level turns z over, and the
 * light with it. */
#include "core/light_bake.h"
#include "core/light_rig.h"
#include "core/n64fog.h"
#include "games/turok3/turok3.h"

static const double NEAR = 16;

void turok3_lights(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file);
    NEED(spec->kind == JSON_OBJECT && spec->count == 4, "%s: needs archive, region, dynamic and bake", overlay->file);
    int64_t number = json_get_int(spec, "archive"), index = json_get_int(spec, "region");
    NEED(number == TUROK3_ARCHIVES[0] || number == TUROK3_ARCHIVES[1], "%s: the arena does not hold the archive %lld", overlay->file,
         (long long)number);
    Archive archive = turok3_archive(pack->source, (int)number);
    NEED(index >= 0 && (size_t)index < archive.regions.count, "%s: archive %lld has no region %lld", overlay->file,
         (long long)number, (long long)index);
    Bytes region = archive.regions.items[index], block = cut(pack->source->data, WORLD_LIGHT_START, WORLD_LIGHT_END);
    /* The light travels away from where it stands, and z turns over. */
    Vec travel = {{-s8(block, 16), -s8(block, 17), s8(block, 18)}};
    Json *rig = authentic_rig(byte_colour(block, 0), byte_colour(block, 8), travel);
    Json *above = fog_of(region, 0, be32(region, 8), NEAR, be_float(region, 16), TUROK3_METRES), *clear = json_get(above, "color");
    Json *air = JSON_NEW({"fog", above}, {"sampling", json_text("three-point")},
                         {"sky", JSON_NEW({"top", clear}, {"horizon", clear})});
    LevelFiles files = level_files(pack, overlay);
    Json *sources = json_list();
    json_push(sources, overlay->row);
    json_push(sources, archive.source);
    json_push(sources, SOURCE_SPAN(pack->source, WORLD_LIGHT_START, WORLD_LIGHT_END, {"slot", 2}));
    const Json *rigs = light_rig_add(pack, &files, json_get(spec, "dynamic"), rig, air, sources);
    light_bake_add(pack, &files, json_get(spec, "bake"), rigs, sources);
}
