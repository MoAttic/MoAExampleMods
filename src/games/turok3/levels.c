/* Every level archive of the third game as it is stored. The scenery and the platforms are drawn and solid, the pools are its water and
 * the warps are its starts. */
#include <math.h>

#include "core/level_view.h"
#include "core/levels/levels.h"
#include "core/number.h"
#include "games/turok3/turok3.h"

enum {
    PARTS_WALKED = 1,
    PARTS_NAME = 8,
    ACTOR_WARP = 13,  /* a device that sends to a warp */
    WARP_ID = 0x24,   /* of its actor record */
    THROWS_WORD = 0x54, /* of a region record */
    THROWS = 0x1000,
};
static const double HOLDING = 0.9; /* of the scenery rows that draw, at least this share holds its mesh, else the rows are misread */

typedef struct {
    Pack *pack;
    Actors actors;
    Warps warps;
    LevelPictures pictures;
    SolidModel **models; /* by the number of the object */
    size_t object_count;
    Ints grey; /* the numbers of the grey pictures */
} Export;

static size_t parts_of(void *context, size_t archive)
{
    const Export *game = context;
    return levels_parts(&TUROK3, game->pack->source, archive).count;
}

/* Each object is read once. A refused one is not kept, so a later archive refuses it too. */
static const SolidModel *model_of(Export *game, int object)
{
    NEED(object >= 0 && (size_t)object < game->object_count, "there is no object %d", object);
    if (!game->models[object]) {
        SolidModel *read = mem(1, sizeof *read);
        *read = solid_model_read(game->pack->source, object, &game->grey);
        game->models[object] = read;
    }
    return game->models[object];
}

/* The models under construction of one level. */
typedef struct {
    PlacedObjects placed;
    Triangles solid;
    Ints objects;
} Built;

static void add_thing(Export *game, Built *built, const Thing *thing, const Matrix *matrix)
{
    const SolidModel *model = model_of(game, thing->object);
    PUSH(&built->objects, thing->object);
    PlacedObject placed = {.object = thing->object, .matrix = *matrix};
    /* An actor that the game hides may name a picture that no placement can show. */
    bool hidden = actor_at(&game->actors, thing->actor).hidden;
    placed.variation = hidden ? 0 : actor_variation(&game->actors, thing->actor);
    for (size_t i = 0; !hidden && i < model->model.batches.count; i++) {
        if (level_picture_add(&game->pictures, &model->model.batches.items[i])) {
            PUSH(&placed.batches, model->model.batches.items[i]);
        }
    }
    if (placed.batches.count) {
        PUSH(&built->placed, placed);
    }
    for (size_t k = 0; k < model->solid.count; k++) {
        const Triangle *face = &model->solid.items[k];
        PUSH(&built->solid, (Triangle){{matrix_apply(matrix, face->corner[0]), matrix_apply(matrix, face->corner[1]),
                                        matrix_apply(matrix, face->corner[2])},
                                       face->surface});
    }
}

static void add_scenery(Export *game, Built *built, const Archive *archive, double metres)
{
    size_t drawing = 0, holding = 0;
    for (size_t i = 0; i < archive->scenery.count; i++) {
        const Thing *thing = &archive->scenery.items[i];
        const SolidModel *model = model_of(game, thing->object);
        Matrix matrix = level_placement(thing->at, thing->scale, thing->turn, metres);
        drawing += model->model.batches.count > 0;
        holding += level_holds(&matrix, thing->bounds, 3, &model->model.batches, metres);
        add_thing(game, built, thing, &matrix);
    }
    NEED((double)holding >= HOLDING * (double)drawing, "only %zu of %zu scenery rows hold their mesh", holding, drawing);
}

/* The source points with their links. A link to a point that does not exist is left out. */
static Json *nav_of(const Archive *archive, const LevelFrame *frame)
{
    Json *points = json_list(), *links = json_list();
    int count = (int)archive->point_count;
    for (int i = 0; i < count; i++) {
        json_push(points, rounded_vec(levels_place(frame, archive->points[i])));
    }
    for (size_t i = 0; i < archive->link_count; i++) {
        NavPointLink link = archive->links[i];
        if (link.from < count && link.to < count) {
            Json *row = json_list();
            json_push(row, json_int(link.from));
            json_push(row, json_int(link.to));
            json_push(row, json_int(link.kind));
            json_push(links, row);
        }
    }
    return JSON_NEW({"points", points}, {"links", links});
}

/* The region that most planes of the ground lie in gives the level its light. Notes the plates that throw a fighter. */
static Bytes main_region(const Export *game, const Archive *archive, size_t number, Texts *notes)
{
    BytesList parts = levels_parts(&TUROK3, game->pack->source, number), walked = members(member(&parts, PARTS_WALKED));
    BytesList planes = table(plain(member(&walked, 2)), 20, true, 0);
    Ints regions = {0};
    for (size_t i = 0; i < planes.count; i++) {
        int region = (int)be16(planes.items[i], 0);
        NEED((size_t)region < archive->regions.count, "a plane of the ground names no region");
        PUSH(&regions, region);
    }
    size_t throwing = 0;
    for (size_t r = 0; r < archive->regions.count; r++) {
        throwing += (be32(archive->regions.items[r], THROWS_WORD) & THROWS) != 0;
    }
    if (throwing) {
        PUSH(notes, text("%zu spring pads are left out, for the game takes none", throwing));
    }
    return archive->regions.items[levels_most(&regions)];
}

static ArchiveLevel read_level(void *context, size_t number)
{
    Export *game = context;
    const LevelFrame frame = {turok3_level_metres(&game->actors.records, (int)number), true};
    Archive archive = turok3_archive(game->pack->source, (int)number);
    BytesList parts = levels_parts(&TUROK3, game->pack->source, number);
    Bytes name = plain(member(&parts, PARTS_NAME));
    ArchiveLevel out = {.name = text("%.*s", (int)name.size, (const char *)name.data), .instances = json_list(),
                        .pickups = json_list(), .sources = json_list(), .own = json_list(), .surfaces = json_list(),
                        .nav = archive.point_count ? nav_of(&archive, &frame) : nullptr, .metres = frame.metres,
                        .mechanisms = turok3_mechanisms(&game->actors, &archive.instances, frame.metres)};
    Built built = {0};
    add_scenery(game, &built, &archive, frame.metres);
    Ints pads = {0};
    size_t platforms = 0;
    for (size_t i = 0; i < archive.instances.count; i++) {
        const Thing *thing = &archive.instances.items[i];
        Actor actor = actor_at(&game->actors, thing->actor);
        json_push(out.instances, levels_instance(thing->object, thing->actor, levels_place(&frame, thing->at), thing->scale));
        if (actor.type == ACTOR_WARP) {
            int key = (int)be32(member(&game->actors.records, (size_t)thing->actor), WARP_ID);
            if (levels_leads_here(&game->warps, key, number)) {
                PUSH(&pads, key);
            }
        }
        if (actor.type == ACTOR_PLATFORM) {
            Matrix matrix = level_placement(thing->at, thing->scale, yaw_quat(thing->yaw), frame.metres);
            add_thing(game, &built, thing, &matrix);
            platforms++;
        }
    }
    if (pads.count) {
        PUSH(&out.notes, text("%zu teleporter pads are left out, for the game takes none", pads.count));
    }
    if (platforms) {
        PUSH(&out.notes, text("%zu platforms stand still where they rest", platforms));
    }
    out.starts = levels_starts(&game->warps, number, &pads, &frame);
    bool warped = out.starts->count;
    for (size_t i = 0; !warped && i < archive.instances.count; i++) {
        const Thing *thing = &archive.instances.items[i];
        if (actor_at(&game->actors, thing->actor).type == ACTOR_PLAYER) {
            json_push(out.starts, levels_start((int64_t)i, levels_place(&frame, thing->at), level_heading(thing->yaw)));
        }
    }
    for (size_t i = 0; i < archive.pickups.count; i++) {
        const Thing *thing = &archive.pickups.items[i];
        json_push(out.pickups, levels_pickup(thing->object, thing->actor, levels_place(&frame, thing->at),
                                             thing->radius * frame.metres));
    }
    NEED(built.placed.count, "the level draws nothing");
    json_push(out.surfaces, JSON_NEW({"solid", json_bool(true)}));
    ease_ramps(&built.solid);
    /* No object of an archive as it is stored is named as the face of a liquid, so each pool stands as high as it says. */
    liquid_mark(&built.solid, &archive.pools, &(Doubles){0}, frame.metres, out.surfaces);
    out.model = level_glb(&built.placed, &game->pictures);
    out.collision = collision_write_triangles(&built.solid);
    out.view = level_view(&built.placed, &game->pictures, &built.solid);
    out.light = turok3_region_light(game->pack->source, &archive, main_region(game, &archive, number, &out.notes), frame.metres);
    size_t coloured = turok3_coloured(&parts, archive.instances.count);
    out.baked = coloured ? "vertex_colors" : "absent";
    if (coloured) {
        PUSH(&out.notes, text("%zu placed objects hold vertex colors that the arena does not paint", coloured));
    }
    ints_unique(&built.objects);
    json_push(out.own, archive.source);
    json_push(out.own, game->actors.source);
    json_push(out.own, game->warps.source);
    json_push(out.sources, archive.source);
    json_push(out.sources, game->actors.source);
    for (size_t i = 0; i < built.objects.count; i++) {
        json_push(out.sources, model_of(game, built.objects.items[i])->model.source);
    }
    return out;
}

void turok3_export_levels(Pack *pack, Arenas *arenas)
{
    Export game = {.pack = pack, .actors = actors_read(pack->source), .warps = warps_read(&TUROK3, pack->source),
                   .pictures = {.pack = pack, .bank = layout_bank(&TUROK3, pack->source, "pictures"),
                                .slot = (int64_t)layout_slot(&TUROK3, "pictures")},
                   .object_count = layout_bank(&TUROK3, pack->source, "objects").count,
                   .grey = grey_pictures(pack->source)};
    game.models = mem(game.object_count, sizeof *game.models);
    LevelBank bank = levels_bank(&TUROK3, pack->source, &game);
    bank.parts = parts_of;
    bank.read = read_level;
    levels_export(pack, &bank, arenas);
}
