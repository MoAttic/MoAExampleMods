/* The light and the clouds of the Turok 2 arenas.
 *
 * The authentic values are read from the user's cartridge, so none is tracked. They hold for Turok 2 only. A 100 byte region record holds
 * the fog colour at byte 0, the colour under water at byte 4, the depth at which fog starts at byte 8 and under water at byte 12, and the
 * far plane at byte 16 and under water at byte 24. The words at bytes 20 and 28 are the field of view. Fog ends at depth 1000 of the
 * screen and never starts after 995. The near plane is 16 units. The screen is cleared with the fog colour. Bytes 10 to 12 of the light
 * block of an archive are the colour of one directional light, bytes 13 to 15 the ambient colour and bytes 17 to 19 the direction towards
 * that light. The level turns z over, and the light with it.
 *
 * The bit 0x100000 in the word at byte 68 of a region turns the clouds on. A cloud layer of the archive gives its texture, its two tints,
 * its height and its opacity. How it moves and how often it repeats is not proved, so the overlay authors it. The regions of the matches
 * have the bit too, over layers that are all empty, and their sky is the colour of the fog. */
#include "core/files.h"
#include "core/light_rig.h"
#include "core/n64fog.h"
#include "core/number.h"
#include "core/schema.h"
#include "games/turok2/turok2.h"

static const double NEAR = 16;
static const uint32_t CLOUDS = 0x100000;

static Json *region_fog(Bytes region, bool under, double metres)
{
    return fog_of(region, under ? 4 : 0, be32(region, under ? 12 : 8), NEAR, be_float(region, under ? 24 : 16), metres);
}

/* Writes sky.json and its texture. The layers of an archive share one picture. */
static void add_sky(Pack *pack, const char *base, const Archive *archive, double metres, const Json *look, Json *reach,
                    Json *sources)
{
    static const char *const kept[] = {"rise", "slide", "drift", "fade"};
    NEED(archive->clouds.count, "%s: the region has clouds, and the archive holds none", base);
    Skin skin = archive->clouds.items[0].skin;
    Spans bank = layout_bank(&TUROK2, pack->source, "pictures");
    Span span = span_at(&bank, (size_t)skin.texture, "texture");
    const char *path = text("textures/%s/sky_%04d_%08x_%08x.png", pack->id, skin.texture, skin.tint.light, skin.tint.dark);
    if (!pack_find(pack, path)) { /* the arenas of one game share their clouds */
        Texture picture = n64_texture(cut(pack->source->data, span.start, span.end), &skin.tint);
        pack_add_from(pack, path, png_write(picture.width, picture.height, picture.frames[0]),
                      SOURCE_SPAN(pack->source, span.start, span.end, {"slot", (int64_t)layout_slot(&TUROK2, "pictures")},
                                  {"index", skin.texture}));
    }
    Json *layers = json_list();
    for (size_t i = 0; i < archive->clouds.count; i++) {
        const CloudLayer *layer = &archive->clouds.items[i];
        NEED(same_skin(layer->skin, skin), "%s: the archive holds no single picture for its clouds", base);
        json_push(layers, JSON_NEW({"height", json_float(rounded(layer->height * metres, 4))}, {"tile", json_get(look, "tile")},
                                   {"opacity", json_float(rounded(layer->opacity, 4))}));
    }
    Json *document = JSON_NEW({"schema", json_text("motech.sky/1")}, {"texture", json_text(path)}, {"reach", reach},
                              {"layers", layers});
    for (size_t i = 0; i < COUNT(kept); i++) {
        json_set(document, kept[i], json_get(look, kept[i]));
    }
    pack_add(pack, text("%s/sky.json", base), json_write(document, false), sources);
}

void turok2_lights(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file);
    NEED(spec->kind == JSON_OBJECT && spec->count == 3, "%s: needs region, dynamic and sky", overlay->file);
    schema_check(json_get(spec, "sky"), schema_load("sky-look"), "sky");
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
    if (be32(region, 68) & CLOUDS && (!arena->scene || archive.clouds.count)) {
        add_sky(pack, files.base, &archive, metres, json_get(spec, "sky"), json_get(above, "far"), sources);
    }
}
