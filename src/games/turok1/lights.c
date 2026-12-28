/* The light and the clouds of the Turok 1 arenas.
 *
 * The authentic values are read from the user's cartridge, so none is tracked. All of it was read from the game's own code and holds
 * for Turok 1 only. A 72 byte region info holds the fog colour at byte 0, the colour under water at byte 4, the depth at which fog
 * starts at byte 8 and under water at byte 12, and the far plane at byte 16 and under water at byte 24. Fog ends at depth 1000 of the
 * screen and never starts after 995. The near plane is 16 units. The screen is cleared with the fog colour. Bytes 13 to 15 of a level
 * header are the grey of the ambient light. One white light shines from (-42, 30, -36). The caustic light that moves under water has
 * no place in the schema and is left out.
 *
 * The sixth part of a level archive is one texture, the clouds. The bit 0x100000 in the word at byte 52 of a region info turns them on
 * while the camera is in that region. They are two flat layers, the lower one drawn last, over a screen of the fog colour and under
 * the level. A layer lies 33.4 steps of 10.24 units over zero plus half the height of the camera, and the second one 13 steps lower.
 * The texture slides back by half the way of the camera and drifts. A layer has its opacity over the camera and fades out when the
 * camera comes near its height.
 *
 * Three things differ from the game on purpose. The game fades a layer in a straight line towards the corners of the view, which
 * leaves a hard edge over the horizon, so here the opacity falls with the square of what is left of reach. The game also draws a layer
 * under a camera that is higher than it, where no player stands, so a layer is drawn from below only. Under water the game moves the
 * layers to the surface, and that is left out. */
#include "core/files.h"
#include "core/light_rig.h"
#include "core/n64fog.h"
#include "core/number.h"
#include "games/turok1/turok1.h"

static const double NEAR = 16, STEP = 10.24;
static const double TILE = 4 * 65536.0 / 384; /* units: the game scales a texture of any size to repeat after this way */
enum { CLOCK = 15 };                          /* the game counts time in fifteenths of a second */
static const uint32_t CLOUDS = 0x100000;

static Json *region_fog(Bytes info, bool under)
{
    return fog_of(info, under ? 4 : 0, be32(info, under ? 12 : 8), NEAR, be_float(info, under ? 24 : 16), TUROK1_METRES);
}

static Json *metres(double units) { return json_float(rounded(units * TUROK1_METRES, 4)); }

static Json *pair(Json *a, Json *b)
{
    Json *out = json_list();
    json_push(out, a);
    json_push(out, b);
    return out;
}

/* height is over zero, rise and slide are parts of the camera's way, drift is in metres each second along x and z, and fade holds the
 * distances under a layer at which it starts to show and shows in full. At the level distance d from the camera a layer shows its
 * opacity times the square of 1 - d / reach, and nothing beyond it. */
static Json *sky_document(const char *texture, Json *reach)
{
    Json *high = JSON_NEW({"height", metres(33.4 * STEP)}, {"tile", metres(TILE)}, {"opacity", json_float(rounded(200 / 255.0, 4))});
    Json *low = JSON_NEW({"height", metres(20.4 * STEP)}, {"tile", metres(2 * TILE)}, {"opacity", json_float(rounded(127 / 255.0, 4))});
    return JSON_NEW({"schema", json_text("motech.sky/1")}, {"texture", json_text(texture)}, {"rise", json_float(0.5)},
                    {"slide", json_float(0.5)}, {"drift", pair(metres(0.768 * CLOCK), metres(1.536 * CLOCK))},
                    {"fade", pair(metres(15.36), metres(61.44))}, {"reach", reach}, {"layers", pair(high, low)});
}

void turok1_lights(Pack *pack, const Overlay *overlay)
{
    const Json *spec = json_read(overlay->data, overlay->file);
    NEED(spec->kind == JSON_OBJECT && spec->count == 2, "%s: needs region_info and dynamic", overlay->file);
    LevelFiles files = level_files(pack, overlay);
    const char *id = strrchr(files.base, '/') + 1;
    const TurokArena *arena = nullptr;
    for (size_t i = 0; i < TUROK1_ARENA_COUNT; i++) {
        arena = !strcmp(TUROK1_ARENAS[i].id, id) ? &TUROK1_ARENAS[i] : arena;
    }
    NEED(arena, "%s: %s is no arena of this game", overlay->file, id);
    Level level = level_read(pack->source, (size_t)arena->archive);
    int64_t number = json_get_int(spec, "region_info");
    NEED(number >= 0 && (size_t)number < level.infos.count, "%s: there is no region info %lld", overlay->file, (long long)number);
    Bytes info = level.infos.items[number], header = plain(level.parts.items[0]);
    static const double white[] = {1, 1, 1};
    Json *colour = json_list();
    for (size_t k = 0; k < COUNT(white); k++) {
        json_push(colour, json_int(1));
    }
    Json *rig = authentic_rig(byte_colour(header, 13), colour, (Vec){{42, -30, 36}});
    Json *above = region_fog(info, false), *clear = json_get(above, "color");
    Json *air = JSON_NEW({"fog", above}, {"underwater", region_fog(info, true)}, {"sampling", json_text("three-point")},
                         {"sky", JSON_NEW({"top", clear}, {"horizon", clear})});
    Json *sources = pair(overlay->row, level.source);
    light_rig_add(pack, &files, json_get(spec, "dynamic"), rig, air, sources);
    if (!(be32(info, 52) & CLOUDS) || !be32(plain(level.parts.items[5]), 0)) { /* a boss room may set the bit and hold no texture */
        return;
    }
    const char *path = text("textures/%s/sky_%04d.png", pack->id, arena->archive);
    if (!pack_find(pack, path)) { /* the arenas of one archive share their clouds */
        Texture clouds = n64_paired_texture(level.parts.items[5], nullptr);
        pack_add_from(pack, path, png_write(clouds.width, clouds.height, clouds.frames[0]), level.source);
    }
    pack_add(pack, text("%s/sky.json", files.base), json_write(sky_document(path, json_get(above, "far")), false), sources);
}
