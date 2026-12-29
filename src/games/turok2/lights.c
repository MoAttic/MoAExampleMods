/* The light of the Turok 2 arenas.
 *
 * The authentic values are read from the user's cartridge, so none is tracked. They hold for Turok 2 only. A 100 byte region record holds
 * the fog colour at byte 0, the colour under water at byte 4, the depth at which fog starts at byte 8 and under water at byte 12, and the
 * far plane at byte 16 and under water at byte 24. The words at bytes 20 and 28 are the field of view. Fog ends at depth 1000 of the
 * screen and never starts after 995. The near plane is 16 units. The screen is cleared with the fog colour. Bytes 10 to 12 of the light
 * block of an archive are the colour of one directional light, bytes 13 to 15 the ambient colour and bytes 17 to 19 the direction towards
 * that light. The level turns z over, and the light with it. */
#include "core/light_rig.h"
#include "core/n64fog.h"
#include "games/turok2/turok2.h"

static const double NEAR = 16;

static Json *region_fog(Bytes region, bool under, double metres)
{
    return fog_of(region, under ? 4 : 0, be32(region, under ? 12 : 8), NEAR, be_float(region, under ? 24 : 16), metres);
}

void turok2_lights(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file);
    NEED(spec->kind == JSON_OBJECT && spec->count == 2, "%s: needs region and dynamic", overlay->file);
    LevelFiles files = level_files(pack, overlay);
    const ArenaRow *arena = arena_row(json_get_text(files.level, "name"));
    Archive archive = turok2_archive(pack->source, arena->archive);
    int64_t number = json_get_int(spec, "region");
    NEED(number >= 0 && (size_t)number < archive.regions.count, "%s: %s has no region %lld", overlay->file, archive.name,
         (long long)number);
    Bytes region = archive.regions.items[number];
    /* The light travels away from where it stands, and z turns over. */
    Vec travel = {{-s8(archive.light, 17), -s8(archive.light, 18), s8(archive.light, 19)}};
    Json *rig = authentic_rig(byte_colour(archive.light, 13), byte_colour(archive.light, 10), travel);
    double metres = arena_metres(arena);
    Json *above = region_fog(region, false, metres), *clear = json_get(above, "color");
    Json *air = JSON_NEW({"fog", above}, {"underwater", region_fog(region, true, metres)}, {"sampling", json_text("three-point")},
                         {"sky", JSON_NEW({"top", clear}, {"horizon", clear})});
    Json *sources = json_list();
    json_push(sources, overlay->row);
    json_push(sources, archive.source);
    light_rig_add(pack, &files, json_get(spec, "dynamic"), rig, air, sources);
}
