/* The way a fighter leaves character select: a vehicle of the disc as a prop, and the path that both take.
 *
 * The disc has z up and faces +y, and the files of the pack have y up and face +z, so every vector turns by (x, y, z) to (-x, z, y). A
 * rider hangs on the seat of the vehicle: its clips place the root from there. The origin of a prop lies on the ground under the seat. */
#include <math.h>

#include "games/gtasa/gtasa.h"

/* The ride goes to the left of the rider, which is the right of a camera in front, at one speed. So the crank keeps step with the
 * legs. */
static const double SPEED = 1.5, SECONDS = 3.5, FACING = 90; /* metres in a second, seconds, degrees */

static Vec stood(Vec v) { return (Vec){{-v.v[0], v.v[2], v.v[1]}}; }

static const PropPart *part_named(const PropParts *parts, const char *name)
{
    for (size_t i = 0; i < parts->count; i++) {
        if (!strcmp(parts->items[i].name, name)) {
            return &parts->items[i];
        }
    }
    fail("the vehicle has no part %s", name);
}

/* How far the mesh of a part reaches from its axle. */
static double wheel_radius(const PropPart *part)
{
    double out = 0;
    for (size_t s = 0; s < part->surfaces.count; s++) {
        const PropSurface *surface = &part->surfaces.items[s];
        for (size_t i = 0; i < surface->mesh.count; i++) {
            Vec at = surface->mesh.items[i].position;
            out = fmax(out, vec_length((Vec){{0, at.v[1], at.v[2]}}));
        }
    }
    NEED(out > 0, "the wheel %s has no mesh", part->name);
    return out;
}

double ride_seat(const PropParts *vehicle)
{
    const PropPart *wheel = part_named(vehicle, "wheel_rear");
    return part_named(vehicle, "ped_frontseat")->at.v[2] - (wheel->at.v[2] - wheel_radius(wheel));
}

enum { PAINTS = 256, PAINT_LINE = 256 };

/* The numbers at the start of a line, whatever stands between them. */
static size_t line_numbers(const char *line, unsigned *out, size_t room)
{
    size_t count = 0;
    while (count < room && *line && *line != '#') {
        if (*line >= '0' && *line <= '9') {
            unsigned value = 0;
            for (; *line >= '0' && *line <= '9'; line++) {
                value = value * 10 + (unsigned)(*line - '0');
            }
            out[count++] = value;
        } else {
            line++;
        }
    }
    return count;
}

/* The two paints of a vehicle. The section col lists the colours in the order of their numbers, and the section car the pairs of each
 * vehicle behind its name. */
static void read_paints(Bytes list, const char *name, uint8_t out[static 2][3])
{
    uint8_t colours[PAINTS][3];
    size_t count = 0, end = 0;
    char section = 0;
    for (size_t at = 0; at < list.size; at = end + 1) {
        for (end = at; end < list.size && list.data[end] != '\n'; end++) {
        }
        const char *line = text("%.*s", (int)(end - at < PAINT_LINE ? end - at : PAINT_LINE), (const char *)list.data + at);
        unsigned numbers[3];
        if (!strncmp(line, "col", 3) || !strncmp(line, "car", 3) || !strncmp(line, "end", 3)) {
            section = line[0] == 'e' || line[3] == '4' ? 0 : line[2];
        } else if (section == 'l' && line_numbers(line, numbers, 3) == 3) {
            NEED(count < PAINTS && numbers[0] < 256 && numbers[1] < 256 && numbers[2] < 256, "the list of paints has a colour that is none");
            for (int k = 0; k < 3; k++) {
                colours[count][k] = (uint8_t)numbers[k];
            }
            count++;
        } else if (section == 'r' && !strncmp(line, name, strlen(name)) && line[strlen(name)] == ',') {
            NEED(line_numbers(line + strlen(name), numbers, 2) == 2 && numbers[0] < count && numbers[1] < count,
                 "the paints of %s are not in the list", name);
            memcpy(out[0], colours[numbers[0]], 3);
            memcpy(out[1], colours[numbers[1]], 3);
            return;
        }
    }
    fail("the list of paints has no vehicle %s", name);
}

void vehicle_paint(PropParts *vehicle, Bytes list, const char *name)
{
    static const uint8_t marks[2][3] = {{60, 255, 0}, {255, 0, 175}};
    uint8_t paints[2][3];
    read_paints(list, name, paints);
    for (size_t i = 0; i < vehicle->count; i++) {
        PropSurfaces *surfaces = &vehicle->items[i].surfaces;
        for (size_t s = 0; s < surfaces->count; s++) {
            uint8_t *colour = surfaces->items[s].colour;
            const uint8_t *paint = !memcmp(colour, marks[0], 3) ? paints[0] : !memcmp(colour, marks[1], 3) ? paints[1] : nullptr;
            if (paint) {
                memcpy(colour, paint, 3);
            }
        }
    }
}

static void push_vec(Doubles *out, Vec v)
{
    for (int k = 0; k < 3; k++) {
        PUSH(out, v.v[k]);
    }
}

/* The place of a text in a list, which gets it when it is new. */
static int64_t text_place(Texts *list, const char *value)
{
    int at = text_index(list->items, list->count, value);
    if (at < 0) {
        PUSH(list, value);
        return (int64_t)list->count - 1;
    }
    return at;
}

/* One material for each surface. A picture is counted once. */
static Json *material_of(const PropSurface *surface, Texts *pictures)
{
    double colour[4];
    for (int k = 0; k < 4; k++) {
        colour[k] = surface->colour[k] / 255.0;
    }
    Json *shade = JSON_NEW({"metallicFactor", json_int(0)}, {"roughnessFactor", json_int(1)}, {"baseColorFactor", json_floats(colour, 4)});
    if (surface->texture) {
        json_set(shade, "baseColorTexture", JSON_NEW({"index", json_int(text_place(pictures, surface->texture))}));
    }
    return JSON_NEW({"pbrMetallicRoughness", shade}, {"doubleSided", json_bool(true)});
}

static Json *primitive_of(Glb *glb, const PropSurface *surface, int64_t material)
{
    Doubles places = {0}, normals = {0}, uvs = {0}, corners = {0};
    for (size_t i = 0; i < surface->mesh.count; i++) {
        const Corner *corner = &surface->mesh.items[i];
        double length = vec_length(corner->normal);
        NEED(length > 0, "a vertex of the vehicle has no normal");
        push_vec(&places, stood(corner->position));
        push_vec(&normals, stood(vec_scaled(corner->normal, 1 / length)));
        PUSH(&uvs, corner->uv[0]);
        PUSH(&uvs, corner->uv[1]);
    }
    for (size_t i = 0; i < 3 * surface->mesh.faces.count; i++) {
        PUSH(&corners, surface->mesh.faces.items[i / 3].corner[i % 3]);
    }
    Json *attributes = JSON_NEW({"POSITION", glb_add(glb, &places, "VEC3", FORM_F32, GL_VERTICES)},
                                {"NORMAL", glb_add(glb, &normals, "VEC3", FORM_F32, GL_VERTICES)},
                                {"TEXCOORD_0", glb_add(glb, &uvs, "VEC2", FORM_F32, GL_VERTICES)});
    return JSON_NEW({"attributes", attributes}, {"indices", glb_add(glb, &corners, "SCALAR", FORM_U16, GL_INDICES)},
                    {"material", json_int(material)});
}

/* The nodes in the tree of the vehicle. The parts stand upright, so a node holds only its way from the part above. */
static Json *node_of(const PropParts *parts, size_t number, int64_t mesh)
{
    const PropPart *part = &parts->items[number];
    Vec way = part->parent < 0 ? part->at : vec_minus(part->at, parts->items[part->parent].at);
    Json *node = JSON_NEW({"name", json_text(part->name)}, {"translation", json_floats(stood(way).v, 3)}), *below = json_list();
    if (mesh >= 0) {
        json_set(node, "mesh", json_int(mesh));
    }
    for (size_t i = 0; i < parts->count; i++) {
        if (parts->items[i].parent == (int)number) {
            json_push(below, json_int((int64_t)i));
        }
    }
    if (below->count) {
        json_set(node, "children", below);
    }
    return node;
}

/* The model of the vehicle with each part as a node. The pictures lie in the pack beside it. */
static Bytes vehicle_model(const Pack *pack, const PropParts *parts, Texts *pictures)
{
    Glb glb = glb_new();
    Json *nodes = json_list(), *roots = json_list(), *meshes = json_list(), *materials = json_list(), *images = json_list(),
         *textures = json_list();
    for (size_t i = 0; i < parts->count; i++) {
        const PropPart *part = &parts->items[i];
        Json *primitives = json_list();
        for (size_t s = 0; s < part->surfaces.count; s++) {
            json_push(primitives, primitive_of(&glb, &part->surfaces.items[s], (int64_t)materials->count));
            json_push(materials, material_of(&part->surfaces.items[s], pictures));
        }
        if (primitives->count) {
            json_push(meshes, JSON_NEW({"name", json_text(part->name)}, {"primitives", primitives}));
        }
        json_push(nodes, node_of(parts, i, primitives->count ? (int64_t)meshes->count - 1 : -1));
        if (part->parent < 0) {
            json_push(roots, json_int((int64_t)i));
        }
    }
    for (size_t i = 0; i < pictures->count; i++) {
        json_push(images, JSON_NEW({"uri", json_text(text("textures/%s/%s.png", pack->id, pictures->items[i]))}));
        json_push(textures, JSON_NEW({"source", json_int((int64_t)i)}));
    }
    Json *scenes = json_list();
    json_push(scenes, JSON_NEW({"nodes", roots}));
    Json *document = JSON_NEW({"scene", json_int(0)}, {"scenes", scenes}, {"nodes", nodes}, {"meshes", meshes}, {"materials", materials});
    if (pictures->count) {
        json_set(document, "images", images);
        json_set(document, "textures", textures);
    }
    return glb_finish(&glb, document);
}

static Json *path_key(double time, double side)
{
    return JSON_NEW({"time", json_tidy(time)}, {"position", json_floats((double[]){side, 0, 0}, 3)}, {"yaw", json_tidy(FACING)});
}

/* The file of the exit. The crank turns once in each round of the clip. */
static Json *exit_file(const Ride *ride, const char *model)
{
    const PropPart *seat = part_named(ride->vehicle, "ped_frontseat"), *wheel = part_named(ride->vehicle, "wheel_rear");
    double radius = wheel_radius(wheel), round = (double)(animation_frames(ride->animation) - 1) / CLIP_RATE;
    NEED(round > 0, "the clip %s has one frame", ride->animation->name);
    Vec under = {{-seat->at.v[0], -seat->at.v[1], radius - wheel->at.v[2]}};
    Json *rolling = json_list(), *path = json_list();
    for (size_t i = 0; i < 2; i++) {
        json_push(rolling, JSON_NEW({"node", json_text(i ? "wheel_rear" : "wheel_front")}, {"radius", json_tidy(radius)}));
    }
    json_push(rolling, JSON_NEW({"node", json_text("chainset")}, {"radius", json_tidy(SPEED * round / (2 * M_PI))}));
    json_push(path, path_key(0, 0));
    json_push(path, path_key(SECONDS, SPEED * SECONDS));
    Json *prop = JSON_NEW({"model", json_text(model)}, {"position", json_floats(stood(under).v, 3)},
                          {"rotation", json_floats((double[]){0, 0, 0, 1}, 4)}, {"rolling", rolling});
    return JSON_NEW({"schema", json_text("motech.select-exit/1")}, {"move", json_text(ride->clip)}, {"loop", json_bool(true)},
                    {"prop", prop}, {"path", path});
}

void ride_write(Pack *pack, const Ride *ride, const char *fighter, Json *sources)
{
    const char *model = text("models/%s/%s.glb", pack->id, ride->name);
    Texts pictures = {0};
    pack_add(pack, model, vehicle_model(pack, ride->vehicle, &pictures), json_copy(sources));
    for (size_t i = 0; i < pictures.count; i++) {
        Picture picture;
        NEED(texture_find(ride->dictionaries[0], pictures.items[i], &picture) ||
                 texture_find(ride->dictionaries[1], pictures.items[i], &picture),
             "no dictionary holds the texture %s of the vehicle", pictures.items[i]);
        pack_add(pack, text("textures/%s/%s.png", pack->id, pictures.items[i]), png_write(picture.width, picture.height, picture.rgba),
                 json_copy(sources));
    }
    pack_add(pack, text("data/%s/%s/select_exit.json", pack->id, fighter), json_write(exit_file(ride, model), false), json_copy(sources));
}
