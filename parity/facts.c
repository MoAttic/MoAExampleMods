#include "facts.h"

#include <math.h>
#include <stdlib.h>

static const double FULL = 255;

/* A lit corner of the scenery: the object, the piece that it belongs to, its place and its color. */
typedef struct {
    int64_t object;
    int piece;
    Vec at, color;
} Lit;

typedef struct {
    Lit *items;
    size_t count, room;
} Lits;

Pack facts_pack(const ZipFiles *files)
{
    Pack out = {0};
    for (size_t i = 0; i < files->count; i++) {
        PUSH(&out, (PackFile){.path = files->items[i].name, .data = files->items[i].data});
    }
    return out;
}

static Vec vec_of(const Json *list)
{
    Vec out;
    json_numbers(list, out.v, 3);
    return out;
}

Vec facts_lit(Vec normal, const Json *rig)
{
    const Json *lights = json_get(rig, "lights"), *light = nullptr;
    for (size_t i = 0; i < lights->count && !light; i++) {
        light = !strcmp(json_get_text(lights->items[i], "type"), "directional") ? lights->items[i] : nullptr;
    }
    NEED(light, "the authentic rig has no directional light");
    Vec ambient = vec_of(json_get(rig, "ambient")), color = vec_of(json_get(light, "color")), out;
    double facing = fmax(0, -vec_dot(normal, vec_of(json_get(light, "direction")))) * json_get_number(light, "intensity");
    for (int k = 0; k < 3; k++) {
        out.v[k] = FULL * fmin(1, ambient.v[k] + facing * color.v[k]);
    }
    return out;
}

/* The number behind a word, such as 1769 of object1769. */
static int64_t number_after(const char *name, const char *word)
{
    size_t size = strlen(word);
    char *end;
    NEED(!strncmp(name, word, size), "%s is no %s of the arena", name, word);
    long long out = strtoll(name + size, &end, 10);
    NEED(end != name + size && !*end, "%s has no number", name);
    return out;
}

static int by_place(const void *left, const void *right)
{
    const Lit *a = left, *b = right;
    int order = (a->object > b->object) - (a->object < b->object);
    order = order ? order : (a->piece > b->piece) - (a->piece < b->piece);
    for (int k = 0; k < 3 && !order; k++) {
        order = (a->at.v[k] > b->at.v[k]) - (a->at.v[k] < b->at.v[k]);
    }
    return order;
}

/* The light of a corner times its paint, as the game multiplies them. */
static Vec painted(Vec light, Vec paint)
{
    for (int k = 0; k < 3; k++) {
        light.v[k] = fmin(FULL, light.v[k] * paint.v[k]);
    }
    return light;
}

/* The mean color of each scenery object over its places. The corners of one piece at one place count as one, for a cartridge splits its
 * corners in another way. */
static void add_light(Json *facts, const Pack *pack, const char *geometry, const Json *level, const Json *rig)
{
    Bytes blob;
    const Json *document = glb_parts(pack_bytes(pack, geometry), &blob);
    const Json *nodes = json_get(document, "nodes"), *meshes = json_get(document, "meshes");
    Scene scene = scene_read(pack, geometry, level);
    Lits lits = {0};
    for (size_t i = 0; i < 3 * scene.faces.count; i++) {
        const SceneFace *face = &scene.faces.items[i / 3];
        if (face->moving) {
            continue;
        }
        const char *name = json_get_text(meshes->items[json_get_int(nodes->items[face->piece], "mesh")], "name");
        Vec color = painted(facts_lit(unit_vec(face->normal[i % 3]), rig), face->paint[i % 3]);
        PUSH(&lits, (Lit){number_after(name, "object"), face->piece, face->corner[i % 3], color});
    }
    NEED(lits.count, "the arena has no scenery");
    qsort(lits.items, lits.count, sizeof *lits.items, by_place);
    Vec total = {0};
    size_t places = 0;
    for (size_t i = 0; i < lits.count;) {
        const Lit *first = &lits.items[i];
        Vec sum = {0};
        size_t same = 0;
        for (; i < lits.count && !by_place(first, &lits.items[i]); i++, same++) {
            sum = vec_add(sum, lits.items[i].color);
        }
        total = vec_add(total, vec_scaled(sum, 1.0 / (double)same));
        places++;
        if (i == lits.count || lits.items[i].object != first->object) {
            json_set(facts, text("light.%lld", (long long)first->object), json_floats(vec_scaled(total, 1.0 / (double)places).v, 3));
            total = (Vec){0};
            places = 0;
        }
    }
}

static Json *picture_fact(Picture picture)
{
    static const char digits[] = "0123456789abcdef";
    size_t size = 4 * picture.width * picture.height;
    char *out = mem(2 * size + 1, 1);
    for (size_t i = 0; i < size; i++) {
        out[2 * i] = digits[picture.rgba[i] >> 4];
        out[2 * i + 1] = digits[picture.rgba[i] & 15];
    }
    return JSON_NEW({"width", json_int((int64_t)picture.width)}, {"height", json_int((int64_t)picture.height)}, {"rgba", json_text(out)});
}

static void add_textures(Json *facts, const Pack *pack, const char *geometry)
{
    Bytes blob;
    const Json *materials = json_get(glb_parts(pack_bytes(pack, geometry), &blob), "materials");
    for (size_t i = 0; i < materials->count; i++) {
        const char *name = json_get_text(materials->items[i], "name");
        if (!strcmp(name, "plain")) {
            continue;
        }
        const Json *shown = json_get(json_get(materials->items[i], "extras"), "variations");
        NEED(shown->count == 1, "%s shows %zu pictures, and the check knows one", name, shown->count);
        json_set(facts, text("texture.%lld", (long long)number_after(name, "tex")), picture_fact(png_read(pack_bytes(pack, shown->items[0]->text))));
    }
}

static void add_lifts(Json *facts, const Json *lifts)
{
    for (size_t i = 0; i < lifts->count; i++) {
        const Json *lift = lifts->items[i], *stops = json_get(lift, "stops"), *leaves = json_get(lift, "leaves");
        long long number = json_get_int(lift, "instance");
        NEED(stops->count == 2 && leaves->count == 2, "the lift %lld has not two stops", number);
        Vec way = vec_minus(vec_of(stops->items[1]), vec_of(stops->items[0]));
        double speed = json_get_number(lift, "speed");
        NEED(speed > 0, "the lift %lld does not move", number);
        json_set(facts, text("lift.travel.%lld", number), json_floats(way.v, 3));
        json_set(facts, text("lift.seconds.%lld", number), json_float(vec_length(way) / speed));
        json_set(facts, text("lift.rest.%lld", number), json_copy(json_get(lift, "rest")));
        json_set(facts, text("lift.leaves.%lld", number), json_text(text("%s, %s", leaves->items[0]->text, leaves->items[1]->text)));
    }
}

Json *facts_of(const Pack *pack, const char *base)
{
    const char *path = text("%s/level.json", base);
    NEED(pack_find(pack, path), "the pack holds no %s: build the installer with -DMODINSTALLER_MAPS=ON", path);
    const Json *level = pack_json(pack, path), *starts = json_get(level, "starts"), *lifts = json_find(level, "lifts");
    const char *geometry = json_get_text(level, "geometry");
    Json *facts = json_object_of(nullptr, 0);
    if (lifts) {
        add_lifts(facts, lifts);
    }
    for (size_t i = 0; i < starts->count; i++) {
        Vec at = vec_of(json_get(starts->items[i], "position"));
        double yaw = fabs(json_get_number(starts->items[i], "yaw"));
        json_set(facts, text("start.%zu", i), json_floats((double[]){at.v[0], at.v[1], at.v[2], yaw}, 4));
    }
    add_textures(facts, pack, geometry);
    add_light(facts, pack, geometry, level, json_get(pack_json(pack, text("%s/lights.json", base)), "authentic"));
    return JSON_NEW({"schema", json_text("cakeunbake.witness/1")}, {"facts", facts});
}
