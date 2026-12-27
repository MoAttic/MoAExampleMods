/* Joins the still pieces of a level with the vertex light that the game gives them. A piece keeps its own vertices, because two pieces of one
 * object stand in different light. */
#include <math.h>

#include "core/number.h"
#include "games/ragewars/ragewars.h"

static const double METRES = 0.02; /* of a unit of the game */
enum { VARIANT = 14, VARIATION = 18 }; /* bytes of an actor record: the model, and the frame of its textures */

/* An object file, which many pieces share. */
typedef struct {
    int object, variant;
    RageModel model;
} HeldModel;

typedef struct {
    GamePack *pack;
    struct {
        HeldModel *items;
        size_t count, room;
    } models;
    struct {
        Material *items;
        size_t count, room;
    } materials;
    RageLevel out;
    struct {
        OldLight *items;
        size_t count, room;
    } old;
    double front, surface; /* the surface that shows its front where its normals point, and all that has normals */
} Join;

static const RageModel *model_of(Join *join, int object, int variant)
{
    for (size_t i = 0; i < join->models.count; i++) {
        if (join->models.items[i].object == object && join->models.items[i].variant == variant) {
            return &join->models.items[i].model;
        }
    }
    const char *path = variant ? text("models/%04d_%02d.glb", object, variant) : text("models/%04d.glb", object);
    PUSH(&join->models, (HeldModel){object, variant, rage_model(game_file(join->pack, path))});
    return &join->models.items[join->models.count - 1].model;
}

static bool same_colour(Vec a, Vec b) { return a.v[0] == b.v[0] && a.v[1] == b.v[1] && a.v[2] == b.v[2]; }

/* The number of the material of a part in the scene. A picture with holes is cut out, because no light passes the rest of it. */
static int material_of(Join *join, const RagePart *part, int variation)
{
    const Json *extras = json_find(part->material, "extras"), *pictures = extras ? json_find(extras, "variations") : nullptr;
    const Json *prim = extras ? json_find(extras, "prim") : nullptr;
    Material made = {0};
    if (pictures && pictures->count) {
        int count = (int)pictures->count;
        made.image = pictures->items[(variation % count + count) % count]->text;
        made.mirror = part->mirror;
    } else {
        double colour[4] = {255, 255, 255, 255};
        if (prim) {
            json_numbers(prim, colour, 4);
        }
        for (size_t k = 0; k < 4; k++) {
            colour[k] = rounded(colour[k] / 255, 4);
        }
        made = scene_plain(colour);
    }
    for (size_t i = 0; i < join->materials.count; i++) {
        const Material *held = &join->materials.items[i];
        bool shown = made.image && held->image && !strcmp(held->image, made.image) && held->mirror == made.mirror;
        if (shown || (!made.image && !held->image && same_colour(held->albedo, made.albedo))) {
            return (int)i;
        }
    }
    PUSH(&join->materials, made.image ? scene_painted(made.image, png_read(game_file(join->pack, made.image)), made.mirror) : made);
    return (int)join->materials.count - 1;
}

/* Adds the surface of a part whose stored normals look out of its front. */
static void judge_front(Join *join, const RagePart *part)
{
    for (size_t i = 0; i < part->face_count; i++) {
        const RageVertex *a = &part->vertices[part->faces[i][0]], *b = &part->vertices[part->faces[i][1]], *c = &part->vertices[part->faces[i][2]];
        Vec facing = vec_cross(vec_minus(b->place, a->place), vec_minus(c->place, a->place));
        Vec normal = vec_add(a->normal, vec_add(b->normal, c->normal));
        double size = sqrt(vec_dot(facing, facing));
        if (size > 0 && vec_dot(normal, normal) > 0) {
            join->surface += size;
            join->front += vec_dot(facing, normal) > 0 ? size : 0;
        }
    }
}

/* Lights the vertices of a part as the game does. One that the game does not light keeps its stored colour, and paint is refused: the bake
 * would take it for light. */
static RagePart lit_part(const RagePart *part, const RagePiece *piece, const RageLights *lights)
{
    RagePart out = *part;
    bool lit = false;
    out.vertices = mem(part->vertex_count, sizeof *out.vertices);
    for (size_t i = 0; i < part->vertex_count; i++) {
        RageVertex vertex = part->vertices[i];
        if (vertex.lit) {
            vertex.colour = rage_shade(vertex.baked, matrix_apply(&piece->matrix, vertex.place),
                                       matrix_way(&piece->matrix, vec_scaled(vertex.normal, 127)), lights);
            lit = true;
        } else {
            NEED(vertex.colour.v[0] == 255 && vertex.colour.v[1] == 255 && vertex.colour.v[2] == 255,
                 "object %d holds a stored colour, and the bake does not read paint", piece->object);
        }
        out.vertices[i] = vertex;
    }
    return lit ? rage_creased(&out) : out;
}

/* The rows of cofactors turn a normal as the matrix turns the surface, for every scale. Answers whether the piece is mirrored. */
static bool cofactors(const Matrix *matrix, Vec turn[static 3])
{
    Vec row[3];
    for (int r = 0; r < 3; r++) {
        row[r] = (Vec){{matrix->v[r][0], matrix->v[r][1], matrix->v[r][2]}};
    }
    for (int r = 0; r < 3; r++) {
        turn[r] = vec_cross(row[(r + 1) % 3], row[(r + 2) % 3]);
    }
    return vec_dot(row[0], turn[0]) < 0;
}

/* The normal of each vertex of the part. A vertex without one takes that of its first face with an area. */
static Vec *normals_of(const RagePart *part)
{
    Vec *out = mem(part->vertex_count, sizeof *out);
    for (size_t i = 0; i < part->vertex_count; i++) {
        out[i] = (Vec){{0, 0, 1}};
    }
    for (size_t i = part->face_count; i-- > 0;) { /* the first face is written last */
        Vec a = part->vertices[part->faces[i][0]].place, u = vec_minus(part->vertices[part->faces[i][1]].place, a);
        Vec facing = vec_cross(u, vec_minus(part->vertices[part->faces[i][2]].place, a));
        for (int k = 0; k < 3 && vec_dot(facing, facing) > 0; k++) {
            out[part->faces[i][k]] = facing;
        }
    }
    for (size_t i = 0; i < part->vertex_count; i++) {
        Vec stored = part->vertices[i].normal;
        out[i] = vec_dot(stored, stored) > 0 ? stored : out[i];
    }
    return out;
}

static double narrow(double value) { return (double)(float)value; }
static Vec narrow_vec(Vec v) { return (Vec){{narrow(v.v[0]), narrow(v.v[1]), narrow(v.v[2])}}; }

/* Places a part in the scene. The swap of y and z is a mirror, which turns faces over. Answers whether they are turned. */
static bool place_part(Join *join, const RagePart *part, const RagePiece *piece, int number, int material)
{
    Vec turn[3], *normals = normals_of(part), *places = mem(part->vertex_count, sizeof *places);
    bool mirrored = cofactors(&piece->matrix, turn);
    for (size_t i = 0; i < part->vertex_count; i++) {
        Vec world = {{vec_dot(turn[0], normals[i]), vec_dot(turn[1], normals[i]), vec_dot(turn[2], normals[i])}};
        double length = sqrt(vec_dot(world, world));
        NEED(length > 0, "a piece is flat, so a surface of it has no side");
        normals[i] = unit_vec(narrow_vec(vec_scaled(world, (mirrored ? -1 : 1) / length)));
        places[i] = narrow_vec(vec_scaled(rage_weld(&piece->matrix, part->vertices[i].place), METRES));
    }
    for (size_t i = 0; i < part->face_count; i++) {
        SceneFace face = {.material = material, .piece = number};
        OldLight old;
        for (int k = 0; k < 3; k++) {
            int vertex = part->faces[i][mirrored && k ? 3 - k : k];
            face.corner[k] = places[vertex];
            face.normal[k] = normals[vertex];
            face.uv[k][0] = narrow(part->vertices[vertex].uv[0]);
            face.uv[k][1] = narrow(part->vertices[vertex].uv[1]);
            for (int c = 0; c < 3; c++) {
                old.corner[k].v[c] = part->vertices[vertex].colour.v[c] / 255;
            }
        }
        PUSH(&join->out.scene.faces, face);
        PUSH(&join->old, old);
    }
    return mirrored;
}

static void add_piece(Join *join, const RageSector *sector, size_t place, size_t number, Bytes actor, const Vec *day)
{
    const RagePiece *piece = &sector->pieces[number];
    int variant = s8(actor, VARIANT), variation = s8(actor, VARIATION);
    if (variant < 0) {
        return;
    }
    const RageModel *model = model_of(join, piece->object, variant);
    LightPiece out = {.sector = (uint32_t)place, .prop = (uint32_t)number, .object = (uint32_t)piece->object, .variant = (uint32_t)variant};
    RageLights lights = rage_lights(sector, number, day);
    for (size_t i = 0; i < model->count; i++) {
        const RagePart *part = &model->parts[i];
        judge_front(join, part);
        RagePart lit = lit_part(part, piece, &lights);
        out.turned = place_part(join, &lit, piece, (int)join->out.pieces.count, material_of(join, part, variation));
        out.corners += 3 * part->face_count;
    }
    if (out.corners) {
        PUSH(&join->out.pieces, out);
    }
}

RageLevel rage_level(GamePack *pack, int number)
{
    const char *base = text("levels/%04d", number);
    Bytes info = game_file(pack, text("%s/level_info.bin", base));
    size_t count;
    const RageSector *sectors = rage_sectors(info, game_file(pack, text("%s/scene_index.bin", base)), &count);
    BytesList actors = rage_directory(game_file(pack, "data/world/scene_geometry.bin"));
    bool volumes = false;
    for (size_t i = 0; i < count; i++) {
        volumes = volumes || sectors[i].volume_count;
    }
    Vec day = volumes ? (Vec){0} : rage_sun(info); /* the sun lights a level only when no sector holds a light volume */
    Join join = {.pack = pack};
    for (size_t s = 0; s < count; s++) {
        for (size_t i = 0; i < sectors[s].piece_count; i++) {
            const RagePiece *piece = &sectors[s].pieces[i];
            if (piece->hidden) {
                continue;
            }
            NEED((size_t)piece->actor < actors.count && actors.items[piece->actor].size > VARIATION,
                 "object %d names actor %d, which the pack does not hold", piece->object, piece->actor);
            add_piece(&join, &sectors[s], s, i, actors.items[piece->actor], volumes ? nullptr : &day);
        }
    }
    NEED(join.out.pieces.count, "level %d draws no still piece", number);
    NEED(join.front >= 0.5 * join.surface, "only %.4f of level %d shows its front where its normals point", join.front / join.surface, number);
    join.out.scene.materials = join.materials.items;
    join.out.scene.material_count = join.materials.count;
    join.out.old = join.old.items;
    return join.out;
}
