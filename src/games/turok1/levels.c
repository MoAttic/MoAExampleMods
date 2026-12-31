/* Every level archive of the first game as it is stored: the walked mesh is its collision, its scenery is drawn, and its warps are
 * its starts.
 *
 * The light is read from the cartridge. A 72 byte region info holds the fog colour at byte 0, the colour under water at byte 4, the
 * depth at which fog starts at byte 8 and under water at byte 12, and the far plane at byte 16 and under water at byte 24. Bytes 13
 * to 15 of a level header are the grey of the ambient light, and one white light shines from (-42, 30, -36). */
#include <math.h>

#include "core/collision.h"
#include "core/levels/levels.h"
#include "core/n64fog.h"
#include "core/number.h"
#include "games/turok1/stored.h"

enum { WET = 1 }; /* flag of a triangle under water */
static const double NEAR = 16;

typedef struct {
    Pack *pack;
    Library library;
    Warps warps;
} Export;

static size_t parts_of(void *context, size_t archive)
{
    const Export *game = context;
    return levels_parts(&TUROK1, game->pack->source, archive).count;
}

/* The library marks an object as read before it reads it. A refusal takes the mark back, so a later archive refuses it too. */
static const SceneObject *object_of(Library *library, int number)
{
    jmp_buf *outer = fail_trap, trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fail_trap = outer;
        library->read[number] = (SceneObject){0};
        fail("object %d: %s", number, text("%s", fail_message));
    }
    const SceneObject *out = library_object(library, number);
    fail_trap = outer;
    return out;
}

static double floor_of(const Level *level, const Walked *t)
{
    double out = INFINITY;
    for (int k = 0; k < 3; k++) {
        out = fmin(out, level->points[t->corner[k]].v[1]);
    }
    return out;
}

static double water_of(const Level *level, const Walked *t) { return be_float(level->infos.items[t->info], 32); }

/* A region whose water height lies under the floor holds no water over it, so the flag of its triangles goes. */
static void dry_floors(Level *level, Texts *notes)
{
    size_t dry = 0;
    for (size_t i = 0; i < level->triangle_count; i++) {
        Walked *t = &level->triangles[i];
        if (t->flags & WET && !(water_of(level, t) > floor_of(level, t))) {
            t->flags &= ~WET;
            dry++;
        }
    }
    if (dry) {
        PUSH(notes, text("%zu triangles carry the water flag under no water and are dry", dry));
    }
}

/* The whole walked mesh, whose stored corner order faces outward. Surface 0 is dry, the others one for each water height. */
static Bytes ground_of(const Level *level, Json **surfaces)
{
    Doubles levels = {0};
    for (size_t i = 0; i < level->triangle_count; i++) {
        if (!(level->triangles[i].flags & WET)) {
            continue;
        }
        double height = water_of(level, &level->triangles[i]);
        size_t at = 0;
        while (at < levels.count && levels.items[at] < height) {
            at++;
        }
        if (at == levels.count || levels.items[at] != height) {
            PUSH(&levels, height);
            memmove(levels.items + at + 1, levels.items + at, (levels.count - 1 - at) * sizeof *levels.items);
            levels.items[at] = height;
        }
    }
    *surfaces = json_list();
    json_push(*surfaces, JSON_NEW({"solid", json_bool(true)}));
    for (size_t i = 0; i < levels.count; i++) {
        json_push(*surfaces,
                  JSON_NEW({"solid", json_bool(true)}, {"water_y", json_float(rounded(levels.items[i] * TUROK1_METRES, 4))}));
    }
    Triangles out = {0};
    for (size_t i = 0; i < level->triangle_count; i++) {
        const Walked *t = &level->triangles[i];
        Triangle triangle = {0};
        for (int k = 0; k < 3; k++) {
            triangle.corner[k] = vec_scaled(level->points[t->corner[k]], TUROK1_METRES);
        }
        for (size_t k = 0; t->flags & WET && k < levels.count; k++) {
            triangle.surface = levels.items[k] == water_of(level, t) ? (int)k + 1 : triangle.surface;
        }
        PUSH(&out, triangle);
    }
    return collision_write_triangles(&out);
}

static Json *region_fog(Bytes info, bool under)
{
    return fog_of(info, under ? 4 : 0, be32(info, under ? 12 : 8), NEAR, be_float(info, under ? 24 : 16), TUROK1_METRES);
}

/* The region that most triangles of the ground lie in gives the level its fog. */
static LevelLight light_of(const Level *level)
{
    Ints regions = {0};
    for (size_t i = 0; i < level->triangle_count; i++) {
        PUSH(&regions, level->triangles[i].info);
    }
    Bytes info = level->infos.items[levels_most(&regions)];
    Json *above = region_fog(info, false), *clear = json_get(above, "color");
    Json *air = JSON_NEW({"fog", above}, {"underwater", region_fog(info, true)}, {"sampling", json_text("three-point")},
                         {"sky", JSON_NEW({"top", clear}, {"horizon", clear})});
    Json *white = json_list();
    for (int k = 0; k < 3; k++) {
        json_push(white, json_int(1));
    }
    return (LevelLight){byte_colour(plain(level->parts.items[0]), 13), white, {{42, -30, 36}}, air};
}

static ArchiveLevel read_level(void *context, size_t archive)
{
    Export *game = context;
    const LevelFrame frame = {TUROK1_METRES, false};
    Level level = level_read(game->pack->source, archive);
    ArchiveLevel out = {.instances = json_list(), .pickups = json_list(), .sources = json_list(), .own = json_list(),
                        .metres = frame.metres};
    Ints pads = {0};
    out.starts = levels_starts(&game->warps, archive, &pads, &frame);
    for (size_t i = 0; i < level.instances.count; i++) {
        const Thing *thing = &level.instances.items[i];
        json_push(out.instances, levels_instance(thing->object, thing->actor, levels_place(&frame, thing->at), thing->scale));
    }
    for (size_t i = 0; i < level.pickups.count; i++) {
        const Thing *thing = &level.pickups.items[i];
        json_push(out.pickups, levels_pickup(thing->object, thing->actor, levels_place(&frame, thing->at),
                                             thing->radius * frame.metres));
    }
    const Placement **placements = (const Placement **)mem(level.placements.count, sizeof *placements);
    for (size_t i = 0; i < level.placements.count; i++) {
        placements[i] = &level.placements.items[i];
        (void)object_of(&game->library, placements[i]->object);
    }
    dry_floors(&level, &out.notes);
    out.collision = ground_of(&level, &out.surfaces);
    Ints objects = {0};
    out.model = level_model(&game->library, placements, level.placements.count, &objects);
    out.light = light_of(&level);
    out.baked = "absent";
    ints_unique(&objects);
    json_push(out.sources, level.source);
    json_push(out.sources, level.actor_source);
    for (size_t i = 0; i < objects.count; i++) {
        json_push(out.sources, library_object(&game->library, objects.items[i])->source);
    }
    json_push(out.own, level.source);
    json_push(out.own, game->warps.source);
    return out;
}

void turok1_export_levels(Pack *pack, Arenas *arenas)
{
    Export game = {.pack = pack, .library = library_open(pack), .warps = warps_read(&TUROK1, pack->source)};
    LevelBank bank = levels_bank(&TUROK1, pack->source, &game);
    bank.parts = parts_of;
    bank.read = read_level;
    levels_export(pack, &bank, arenas);
}
