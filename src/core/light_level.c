#include "core/light_level.h"

#include <math.h>

#include "core/collision.h"
#include "core/light_air.h"
#include "core/light_look.h"
#include "core/light_rig.h"
#include "core/light_tiles.h"
#include "core/parallel.h"
#include "core/schema.h"
#include "core/sha256.h"
#include "shimmy/payload.h"

static const double STEP = 2;       /* metres between two probes */
static const double WIDE_STEP = 4;  /* the same where they are only counted for their mean */
static const double QUALITY = 2;    /* the step of the waves of the tiles, in steps of 255 on screen */
static const double DIMMEST = 1e-6; /* the least scale of an image */
enum { TRIES = 4, IMAGES = 4, VISIBILITY = 3 }; /* places along an edge of a triangle at which its old light is read */

static const struct {
    const char *name;
    LightPart part;
} PARTS_OF_FILE[VISIBILITY] = {{"lamps", PART_LAMPS}, {"sky", PART_SKY}, {"bounce", PART_BOUNCE}};

static uint8_t stored_byte(double value, double scale) { return (uint8_t)fmin(255, 255 * sqrt(value / scale) + 0.5); }

double light_level_floor(const Scene *scene, const OldLight *old, double percentile)
{
    Weighed *rows = mem(scene->faces.count * TRIES * (TRIES + 1) / 2, sizeof *rows);
    size_t count = 0;
    for (size_t i = 0; i < scene->faces.count; i++) {
        Vec cross = triangle_normal(scene->faces.items[i].corner);
        double area = sqrt(vec_dot(cross, cross)), light[3];
        for (int c = 0; c < 3; c++) {
            const double *stored = old[i].corner[c].v;
            light[c] = look_luma((Vec){{look_decoded(stored[0]), look_decoded(stored[1]), look_decoded(stored[2])}});
        }
        for (int a = 0; a < TRIES; a++) {
            for (int b = 0; b < TRIES - a; b++) {
                double s = (a + 1 / 3.0) / TRIES, t = (b + 1 / 3.0) / TRIES;
                rows[count++] = (Weighed){(1 - s - t) * light[0] + s * light[1] + t * light[2], area};
            }
        }
    }
    return look_encoded(look_floor_of(rows, count, percentile));
}

/* The pieces and the image coordinates of their corners. */
static Bytes corners_file(const LightPieces *pieces, const Charts *charts)
{
    const Point *points = charts_corners(charts);
    size_t all = 3 * charts->faces->count, held = 0;
    Buffer table = {0}, out = {0};
    put_text(&table, "MTBL");
    put_le32(&table, 1);
    put_le32(&table, (uint32_t)pieces->count);
    put_le32(&table, (uint32_t)all);
    for (size_t i = 0; i < pieces->count; i++) {
        const LightPiece *piece = &pieces->items[i];
        NEED(piece->corners && piece->corners % 3 == 0 && piece->corners <= all - held, "piece %zu does not fit the %zu corners of the bake", i, all);
        const uint32_t row[] = {piece->sector, piece->prop, piece->object, piece->variant, (uint32_t)held, (uint32_t)piece->corners};
        for (size_t k = 0; k < COUNT(row); k++) {
            put_le32(&table, row[k]);
        }
        for (size_t c = 0; c < piece->corners; c++) {
            size_t place = piece->turned && c % 3 ? 3 - c % 3 : c % 3; /* the second and the third corner change places */
            const Point *point = &points[held + c / 3 * 3 + place];
            put_f32(&out, point->u);
            put_f32(&out, point->v);
        }
        held += piece->corners;
    }
    NEED(held == all, "the pieces hold %zu corners and the bake %zu", held, all);
    put_bytes(&table, bytes_of(&out));
    return bytes_of(&table);
}

static double largest(const Vec *values, double most)
{
    for (int i = 0; i < 3 * FACES; i++) {
        most = fmax(most, values[i / 3].v[i % 3]);
    }
    return most;
}

static void put_faces(Buffer *out, const Vec *values, double scale)
{
    for (int i = 0; i < 3 * FACES; i++) {
        put_u8(out, stored_byte(values[i / 3].v[i % 3], scale));
    }
}

static Bytes probes_file(const Air *air)
{
    double sky = DIMMEST, bounce = DIMMEST;
    for (size_t i = 0; i < air->probe_count; i++) {
        sky = largest(air->probes[i].sky, sky);
        bounce = largest(air->probes[i].bounce, bounce);
    }
    Buffer out = {0};
    put_text(&out, "MTLP");
    put_le32(&out, 1);
    for (int k = 0; k < 3; k++) {
        put_f32(&out, air->origin.v[k]);
    }
    for (int k = 0; k < 3; k++) {
        put_f32(&out, air->step);
    }
    for (int k = 0; k < 3; k++) {
        put_le32(&out, (uint32_t)air->count[k]);
    }
    put_f32(&out, sky);
    put_f32(&out, bounce);
    for (size_t i = 0; i < air->probe_count; i++) {
        put_u8(&out, air->probes[i].valid);
        put_faces(&out, air->probes[i].sky, sky);
        put_faces(&out, air->probes[i].bounce, bounce);
    }
    return bytes_of(&out);
}

typedef struct {
    const Layers *layers;
    int channels[NAMED];
    double scales[VISIBILITY];
    Bytes files[IMAGES];
} Pictures;

/* Makes one image. They are packed side by side, since packing takes longer than the pixels. */
static void make_picture(void *context, size_t number)
{
    Pictures *out = context;
    const Layers *layers = out->layers;
    size_t texels = LIGHT_WIDTH * layers->height;
    uint8_t *pixels = mem(texels, 4);
    if (number == VISIBILITY) {
        for (size_t n = 0; n < layers->named_count; n++) {
            for (size_t i = 0; i < texels; i++) {
                float open = layers->named[n].open[i];
                if (open != 0) { /* lights of one channel never reach the same texel */
                    pixels[4 * i + (size_t)out->channels[n]] = (uint8_t)(255 * (double)open + 0.5);
                }
            }
        }
    } else {
        const double *light = layers->parts[PARTS_OF_FILE[number].part];
        double most = DIMMEST;
        for (size_t i = 0; i < 3 * texels; i++) {
            most = fmax(most, light[i]);
        }
        for (size_t i = 0; i < 4 * texels; i++) {
            pixels[i] = i % 4 == 3 ? 255 : stored_byte(light[i / 4 * 3 + i % 4], most);
        }
        out->scales[number] = most;
    }
    out->files[number] = png_write_small(LIGHT_WIDTH, layers->height, pixels);
}

static Json *channels_of(const Pictures *pictures)
{
    static const char *const letters[] = {"r", "g", "b", "a"};
    Json *out = json_object_of(nullptr, 0);
    for (size_t i = 0; i < pictures->layers->named_count; i++) {
        json_set(out, pictures->layers->named[i].name, json_text(letters[pictures->channels[i]]));
    }
    return out;
}

/* The tracked form: the profile, and the brightness of the walls. */
static ZipFiles tile_files(const LightLevel *level, const Lit *lit, const Layers *layers, double exposure, Air *air)
{
    int channels[NAMED];
    ZipFiles out = {0};
    layers_channels(layers, channels);
    *air = air_measure(lit, layers, WIDE_STEP);
    const TilesInput input = {.lit = lit, .layers = layers, .old = level->old, .air = air, .channels = channels,
                              .source = json_get_text(level->sources, level->built), .exposure = exposure, .quality = QUALITY};
    PUSH(&out, (ZipFile){text("%s.json", level->base), light_profile_write(level->profile)});
    PUSH(&out, (ZipFile){text("%s.tiles", level->base), light_tiles_file(&input)});
    return out;
}

ZipFiles light_level_bake(const LightLevel *level, LightReport *report)
{
    LightProfile profile = light_profile_read(level->profile, level->name, level->level);
    Lit lit = lit_open(&level->scene, &profile);
    Layers layers = layers_bake(&lit);
    double dark = light_level_floor(&level->scene, level->old, profile.percentile), ratio;
    double exposure = layers_judge(&layers, &profile, dark, &ratio);
    if (profile.keeps) {
        light_keep(&lit, &layers, level->old, exposure, level->far, level->far_count);
    }
    if (level->built) {
        Air counted;
        ZipFiles tiles = tile_files(level, &lit, &layers, exposure, &counted);
        *report = (LightReport){.width = LIGHT_WIDTH, .height = layers.height, .probes = counted.probe_count, .valid_probes = counted.valid,
                                .key_to_fill = ratio, .floor = dark, .exposure = exposure};
        return tiles;
    }
    Pictures pictures = {.layers = &layers};
    layers_channels(&layers, pictures.channels);
    Air air = air_measure(&lit, &layers, STEP);
    (void)shimmy_crc32(0, (const uint8_t[]){0}, 1); /* it makes its table at the first call */
    parallel(IMAGES, make_picture, &pictures);
    Bytes given = light_profile_write(level->profile);
    const char *corners = text("%s/baked_light.bin", level->base), *probes = text("%s/light_probes.bin", level->base);
    const char *visibility = text("%s_visibility.png", level->texture);
    ZipFiles out = {0};
    PUSH(&out, (ZipFile){text("%s/light_profile.json", level->base), given});
    PUSH(&out, (ZipFile){corners, corners_file(&level->pieces, &lit.charts)});
    PUSH(&out, (ZipFile){probes, probes_file(&air)});
    PUSH(&out, (ZipFile){visibility, pictures.files[VISIBILITY]});
    Json *parts = json_object_of(nullptr, 0);
    for (size_t i = 0; i < VISIBILITY; i++) {
        const char *image = text("%s_%s.png", level->texture, PARTS_OF_FILE[i].name);
        PUSH(&out, (ZipFile){image, pictures.files[i]});
        json_set(parts, PARTS_OF_FILE[i].name, JSON_NEW({"image", json_text(image)}, {"scale", json_float(pictures.scales[i])}));
    }
    Json *document = JSON_NEW({"schema", json_text("motech.baked-light/1")}, {"level", json_text(level->name)},
                              {"source", json_copy(level->sources)}, {"profile", json_text(sha256_text(given))},
                              {"width", json_int(LIGHT_WIDTH)}, {"height", json_int((int64_t)layers.height)},
                              {"texels_per_metre", json_float(profile.density)}, {"corners", json_text(corners)},
                              {"probes", json_text(probes)}, {"parts", parts},
                              {"visibility", JSON_NEW({"image", json_text(visibility)}, {"channels", channels_of(&pictures)})},
                              {"exposure", json_float(exposure)}, {"ceiling", json_float(profile.ceiling)});
    schema_check(document, schema_load("baked_light"), level->name);
    PUSH(&out, (ZipFile){text("%s/baked_light.json", level->base), json_write(document, false)});
    *report = (LightReport){.width = LIGHT_WIDTH, .height = layers.height, .probes = air.probe_count, .valid_probes = air.valid,
                            .key_to_fill = ratio, .floor = dark, .exposure = exposure};
    return out;
}

/* What the authentic rig of a level gives to each corner, as stored values: its ambient colour and its directional lights. */
static OldLight *rig_light(const Scene *scene, const Json *rig)
{
    OldLight *out = mem(scene->faces.count, sizeof *out);
    const Json *lights = json_get(rig, "lights");
    Vec ambient;
    json_numbers(json_get(rig, "ambient"), ambient.v, 3);
    for (size_t i = 0; i < 3 * scene->faces.count; i++) {
        Vec light = ambient;
        for (size_t n = 0; n < lights->count; n++) {
            const Json *row = lights->items[n];
            Vec way, colour;
            NEED(!strcmp(json_get_text(row, "type"), "directional"), "the light of the cartridge is no directional one");
            json_numbers(json_get(row, "direction"), way.v, 3);
            json_numbers(json_get(row, "color"), colour.v, 3);
            double facing = -vec_dot(scene->faces.items[i / 3].normal[i % 3], way);
            light = vec_add(light, vec_scaled(colour, fmax(0, facing) * json_get_number(row, "intensity")));
        }
        for (int k = 0; k < 3; k++) {
            out[i / 3].corner[i % 3].v[k] = fmin(1, light.v[k]);
        }
    }
    return out;
}

static void add_source(Json *sources, const Pack *pack, const char *path)
{
    if (!json_find(sources, path)) {
        json_set(sources, path, json_text(sha256_text(pack_bytes(pack, path))));
    }
}

void light_level_apply(Pack *pack, const Overlay *overlay)
{
    LevelFiles files = level_files(pack, overlay);
    const char *geometry = text("%s/level.glb", files.base), *rigs = text("%s/lights.json", files.base);
    const char *arena = strrchr(files.base, '/') + 1;
    LightLevel level = {.name = text("%s:%s", pack->id, arena), .base = files.base, .texture = text("textures/%s/%s", pack->id, arena),
                        .profile = json_read(overlay->data, overlay->file), .level = files.level, .scene = scene_read(pack, geometry, files.level)};
    level.old = rig_light(&level.scene, json_get(pack_json(pack, rigs), "authentic"));
    const SceneFaces *faces = &level.scene.faces;
    for (size_t i = 0; i < faces->count; i++) {
        if (!i || faces->items[i].piece != faces->items[i - 1].piece) {
            PUSH(&level.pieces, (LightPiece){.sector = WHOLE_LEVEL, .prop = (uint32_t)faces->items[i].piece});
        }
        level.pieces.items[level.pieces.count - 1].corners += 3;
    }
    Json *sources = json_object_of(nullptr, 0), *row = json_list();
    add_source(sources, pack, geometry);
    add_source(sources, pack, rigs);
    add_source(sources, pack, text("%s/level.json", files.base));
    for (size_t i = 0; i < level.scene.material_count; i++) {
        if (level.scene.materials[i].image) {
            add_source(sources, pack, level.scene.materials[i].image);
        }
    }
    level.sources = sources;
    json_push(row, overlay->row);
    LightReport report;
    ZipFiles made = light_level_bake(&level, &report);
    for (size_t i = 0; i < made.count; i++) {
        pack_add(pack, made.items[i].name, made.items[i].data, row);
    }
}
