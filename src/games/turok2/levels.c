/* Every level archive of the second game as it is stored, built as the arenas of the matches are: the walked mesh and the drawn faces
 * are its ground, the scenery, the props and the platforms are drawn, and the warps are its starts. */
#include "core/level_view.h"
#include "core/levels/levels.h"
#include "core/number.h"
#include "games/turok2/turok2.h"

enum { FLAGS = 68, WARP_ID = 72, PAD = 0x240000 }; /* of a region record. One with both bits and a warp number is a pad */

typedef struct {
    Pack *pack;
    Cart *cart;
    Warps warps;
} Export;

static size_t parts_of(void *context, size_t archive)
{
    const Export *game = context;
    return levels_parts(&TUROK2, game->pack->source, archive).count;
}

/* The keys of the warps that a pad of the archive leads to. They are no starts. */
static Ints pads_of(const Export *game, const Archive *archive, size_t number, Texts *notes)
{
    Ints out = {0};
    for (size_t r = 0; r < archive->regions.count; r++) {
        Bytes region = archive->regions.items[r];
        int key = (int)be16(region, WARP_ID);
        if ((be32(region, FLAGS) & PAD) == PAD && key && levels_leads_here(&game->warps, key, number)) {
            PUSH(&out, key);
        }
    }
    if (out.count) {
        PUSH(notes, text("%zu teleporter pads are left out, for the game takes none", out.count));
    }
    return out;
}

/* Names what of the light of the cartridge the arena holds in another form. */
static void note_lights(const Archive *archive, Texts *notes)
{
    size_t flickering = 0;
    for (size_t i = 0; i < archive->lights.count; i++) {
        flickering += archive->lights.items[i].flickers;
    }
    if (flickering) {
        PUSH(notes, text("%zu light volumes flicker and are painted at rest", flickering));
    }
    if (archive->flat.count) {
        PUSH(notes, text("%zu light volumes have no size and light nothing", archive->flat.count));
    }
    if (!archive->lights.count && !archive->flat.count) {
        PUSH(notes, text("the level holds no light volume, so the sun lights it"));
    } else if (!archive->lights.count) {
        PUSH(notes, text("the level holds no light volume that lights, so its ground takes the darkest colour"));
    }
}

static ArchiveLevel read_level(void *context, size_t number)
{
    Export *game = context;
    Cart *cart = game->cart;
    const LevelFrame frame = {TUROK2_METRES, true};
    Archive archive = turok2_archive(game->pack->source, number);
    ArchiveLevel out = {.name = archive.name, .instances = json_list(), .pickups = json_list(), .sources = json_list(),
                        .own = json_list(), .metres = frame.metres};
    turok2_check_rows(&archive, cart, archive.name, frame.metres);
    Ints pads = pads_of(game, &archive, number, &out.notes);
    out.starts = levels_starts(&game->warps, number, &pads, &frame);
    bool warped = out.starts->count;
    for (size_t i = 0; i < archive.instances.count; i++) {
        const Thing *thing = &archive.instances.items[i];
        Vec at = levels_place(&frame, thing->at);
        if (!warped && cart_actor(cart, thing->actor) == ACTOR_PLAYER) {
            json_push(out.starts, levels_start((int64_t)i, at, level_heading(thing->yaw)));
        }
        json_push(out.instances, levels_instance(thing->object, thing->actor, at, thing->scale));
    }
    for (size_t i = 0; i < archive.pickups.count; i++) {
        const Thing *thing = &archive.pickups.items[i];
        json_push(out.pickups, levels_pickup(thing->object, thing->actor, levels_place(&frame, thing->at),
                                             thing->radius * frame.metres));
    }
    Triangles solid = ground_walked(&archive, 0, frame.metres, &out.surfaces);
    PlacedObjects placed = turok2_stand(&archive, cart, frame.metres, &solid);
    ground_add_drawn(&solid, &placed, &cart->pictures, 0);
    platforms_add(cart, &archive, frame.metres, &placed, &solid);
    ground_sink(&solid, out.surfaces);
    NEED(placed.count, "the level draws nothing");
    out.model = level_glb(&placed, &cart->pictures);
    out.collision = collision_write_triangles(&solid);
    out.view = level_view(&placed, &cart->pictures, &solid);
    Ints regions = {0};
    for (size_t i = 0; i < archive.triangle_count; i++) {
        PUSH(&regions, archive.triangles[i].region);
    }
    out.light = turok2_region_light(&archive, archive.regions.items[levels_most(&regions)], frame.metres);
    out.baked = "light_volumes";
    note_lights(&archive, &out.notes);
    Ints objects = {0};
    for (size_t i = 0; i < placed.count; i++) {
        PUSH(&objects, placed.items[i].object);
    }
    ints_unique(&objects);
    json_push(out.own, archive.source);
    json_push(out.own, cart->actor_source);
    json_push(out.own, game->warps.source);
    json_push(out.sources, archive.source);
    json_push(out.sources, cart->actor_source);
    for (size_t i = 0; i < objects.count; i++) {
        json_push(out.sources, cart_model(cart, objects.items[i])->source);
    }
    return out;
}

void turok2_export_levels(Pack *pack, Cart *cart, Arenas *arenas)
{
    Export game = {.pack = pack, .cart = cart, .warps = warps_read(&TUROK2, pack->source)};
    /* An archive as it is stored names no set of the matches, so it keeps all pictures of a texture. */
    cart->pictures.sets = 0;
    cart->pictures.list.count = 0;
    LevelBank bank = levels_bank(&TUROK2, pack->source, &game);
    bank.parts = parts_of;
    bank.read = read_level;
    levels_export(pack, &bank, arenas);
}
