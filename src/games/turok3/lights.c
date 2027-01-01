/* The light of the Turok 3 arenas.
 *
 * The authentic values are read from the user's cartridge, so none is tracked. All of it was read from the game's own code and holds for
 * Turok 3 only. A 136 byte region record holds the fog colour at byte 0, the colour under water at byte 4, the depth at which fog starts at
 * byte 8 and under water at byte 12, and the far plane at byte 16 and under water at byte 24. The words at bytes 20 and 28 are the field of
 * view. Fog ends at depth 1000 of the screen and never starts after 995. The near plane is 16 units. The screen is cleared with the fog
 * colour. A static light block of the program holds the grey ambient colour, the colour of one directional light and the direction towards
 * that light. The program animates the block for an effect only, so the stored values are the normal light. The level turns z over, and the
 * light with it. */
#include "core/light_rig.h"
#include "core/n64fog.h"
#include "games/turok3/turok3.h"

static const double NEAR = 16;

LevelLight turok3_region_light(const Source *source, const Archive *archive, Bytes region, double metres)
{
    const size_t at = source_place(source, WORLD_LIGHT);
    Bytes block = cut(source->data, at, at + WORLD_LIGHT_SIZE);
    Json *above = fog_of(region, 0, be32(region, 8), NEAR, be_float(region, 16), metres), *clear = json_get(above, "color");
    Json *air = JSON_NEW({"fog", above}, {"sampling", json_text("three-point")},
                         {"sky", JSON_NEW({"top", clear}, {"horizon", clear})});
    if (archive->pools.count) {
        Bytes wet = archive->regions.items[archive->pools.items[0].region];
        json_set(air, "underwater", fog_of(wet, 4, be32(wet, 12), NEAR, be_float(wet, 24), metres));
    }
    /* The light travels away from where it stands, and z turns over. */
    return (LevelLight){byte_colour(block, 0), byte_colour(block, 8), {{-s8(block, 16), -s8(block, 17), s8(block, 18)}}, air};
}

void turok3_lights(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file);
    NEED(spec->kind == JSON_OBJECT && spec->count == 3, "%s: needs archive, region and dynamic", overlay->file);
    int64_t number = json_get_int(spec, "archive"), index = json_get_int(spec, "region");
    LevelFiles files = level_files(pack, overlay);
    const char *id = strrchr(files.base, '/') + 1;
    bool held = false;
    for (size_t i = 0; i < ARENA_ROWS; i++) {
        held = held || (!strcmp(TUROK3_ARENAS[i].id, id) && TUROK3_ARENAS[i].archive == number);
    }
    NEED(held, "%s: the arena %s does not hold the archive %lld", overlay->file, id, (long long)number);
    Archive archive = turok3_archive(pack->source, (int)number);
    NEED(index >= 0 && (size_t)index < archive.regions.count, "%s: archive %lld has no region %lld", overlay->file,
         (long long)number, (long long)index);
    LevelLight light = turok3_region_light(pack->source, &archive, archive.regions.items[index], TUROK3_METRES);
    Json *rig = authentic_rig(light.ambient, light.colour, light.travel);
    Json *sources = json_list();
    json_push(sources, overlay->row);
    json_push(sources, archive.source);
    const size_t at = source_place(pack->source, WORLD_LIGHT);
    json_push(sources, SOURCE_SPAN(pack->source, at, at + WORLD_LIGHT_SIZE, {"slot", 2}));
    light_rig_add(pack, &files, json_get(spec, "dynamic"), rig, light.air, sources);
}
