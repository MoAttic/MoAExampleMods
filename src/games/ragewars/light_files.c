/* The tracked light files, made of finished bakes. */
#include <stdlib.h>

#include "core/files.h"
#include "core/light_tiles.h"
#include "core/parallel.h"
#include "core/sha256.h"
#include "games/ragewars/ragewars.h"

enum { LEVELS = 36, EDITIONS = 8, AIR_START = 8, NOTHING = 0 };

/* The files of one edition: the pack that the game made of the cartridge, and the bake of it. */
typedef struct {
    ZipFiles game, light;
} Edition;

typedef struct {
    Edition editions[EDITIONS];
    size_t count;
    ZipFile files[LEVELS][3];
    const char *lines[LEVELS];
} Work;

/* The bake of one edition of a level. */
typedef struct {
    TilesBuild build;
    TilesInput form; /* without the builds */
    Bytes profile;
} Read;

static const Json *image_of(const Json *document, const char *part) { return json_get(json_get(document, "parts"), part); }

static Picture picture(GamePack *pack, const Json *image, const TilesInput *form)
{
    Picture out = png_read(game_file(pack, json_get_text(image, "image")));
    NEED(out.width == LIGHT_WIDTH && out.height == form->height, "an image of the bake has another size");
    return out;
}

static void need_black(GamePack *pack, const Json *document, const char *part, const TilesInput *form)
{
    Picture image = picture(pack, image_of(document, part), form);
    for (size_t i = 0; i < 4 * image.width * image.height; i++) {
        NEED(i % 4 == 3 || image.rgba[i] == NOTHING, "the %s of the bake is not black, and the light files have no place for it", part);
    }
}

static TilesLamp *lamps_of(const Json *channels)
{
    TilesLamp *out = mem(channels->count + 1, sizeof *out);
    for (size_t i = 0; i < channels->count; i++) {
        const char *letter = strchr("rgba", json_get_text(channels, channels->keys[i])[0]);
        NEED(letter && *letter, "the lamp %s has no channel", channels->keys[i]);
        out[i] = (TilesLamp){channels->keys[i], (int)(letter - "rgba")};
    }
    return out;
}

/* Takes the texels of every wall out of both images, in the order of the walls. */
static uint8_t *texels_of(const Charts *charts, const size_t *order, const Picture *lamps, const Picture *open)
{
    size_t count = 0, at = 0;
    for (size_t i = 0; i < charts->count; i++) {
        count += chart_size(&charts->items[i]);
    }
    uint8_t *out = mem(count, TEXEL_BYTES);
    for (size_t i = 0; i < charts->count; i++) {
        const Chart *chart = &charts->items[order[i]];
        for (int t = 0; t < chart->size[0] * chart->size[1]; t++, at += TEXEL_BYTES) {
            size_t from = 4 * chart_texel(chart, t % chart->size[0], t / chart->size[0]);
            memcpy(out + at, lamps->rgba + from, 3);
            memcpy(out + at + 3, open->rgba + from, 4);
        }
    }
    return out;
}

/* Every texel outside of the walls has to be black, since the reader leaves it so. */
static void need_no_more(const Charts *charts, const Picture *lamps, const Picture *open)
{
    bool *inside = mem(lamps->width * lamps->height, sizeof *inside);
    for (size_t i = 0; i < charts->count; i++) {
        const Chart *chart = &charts->items[i];
        for (int t = 0; t < chart->size[0] * chart->size[1]; t++) {
            inside[chart_texel(chart, t % chart->size[0], t / chart->size[0])] = true;
        }
    }
    for (size_t i = 0; i < 4 * lamps->width * lamps->height; i++) {
        NEED(inside[i / 4] || (open->rgba[i] == NOTHING && (i % 4 == 3 || lamps->rgba[i] == NOTHING)), "the bake holds light outside of its walls");
    }
}

static Read read_edition(const Edition *edition, int number)
{
    GamePack game = {.files = edition->game, .read = json_object_of(nullptr, 0)}, light = {.files = edition->light, .read = json_object_of(nullptr, 0)};
    const char *base = text("levels/ragewars-light/%04d", number), *source = text("levels/%04d/scene_index.bin", number);
    const Json *document = json_read(game_file(&light, text("%s/baked-light.json", base)), "baked-light.json");
    const Json *visibility = json_get(document, "visibility"), *channels = json_get(visibility, "channels"), *lamps = image_of(document, "lamps");
    Read out = {.profile = game_file(&light, text("%s/light-profile.json", base)),
                .build = {.source = json_get_text(json_get(document, "source"), source),
                          .exposure = json_get_number(document, "exposure"),
                          .scale = json_get_number(lamps, "scale")},
                .form = {.density = json_get_number(document, "texels_per_metre"),
                         .ceiling = json_get_number(document, "ceiling"),
                         .height = (size_t)json_get_int(document, "height"),
                         .lamps = lamps_of(channels),
                         .lamp_count = channels->count}};
    NEED(!strcmp(out.build.source, sha256_text(game_file(&game, source))), "level %d was baked from another pack of the game", number);
    NEED(!strcmp(json_get_text(document, "profile"), sha256_text(out.profile)), "the bake of level %d has another profile", number);
    SceneFaces *faces = mem(1, sizeof *faces);
    *faces = rage_level(&game, number).scene.faces;
    Charts charts = charts_make(faces, out.form.density);
    size_t *order = light_tiles_order(&charts);
    int(*walls)[2] = mem(charts.count, sizeof *walls);
    for (size_t i = 0; i < charts.count; i++) {
        memcpy(walls[i], charts.items[order[i]].size, sizeof walls[i]);
    }
    NEED(charts.height == out.form.height, "the bake of level %d has other walls", number);
    out.form.walls = (const int(*)[2])walls;
    out.form.wall_count = charts.count;
    Picture colours = picture(&light, lamps, &out.form), open = picture(&light, visibility, &out.form);
    need_black(&light, document, "sky", &out.form);
    need_black(&light, document, "bounce", &out.form);
    need_no_more(&charts, &colours, &open);
    out.build.texels = texels_of(&charts, order, &colours, &open);
    Bytes air = game_file(&light, text("%s/light-probes.bin", base));
    out.build.air = cut(air, AIR_START, air.size);
    return out;
}

/* Two builds share all but their light. */
static void need_same_form(const Read *a, const Read *b, int number)
{
    const TilesInput *x = &a->form, *y = &b->form;
    bool same = x->density == y->density && x->ceiling == y->ceiling && x->height == y->height && x->wall_count == y->wall_count &&
                !memcmp(x->walls, y->walls, x->wall_count * sizeof *x->walls) && x->lamp_count == y->lamp_count && same_bytes(a->profile, b->profile);
    for (size_t i = 0; same && i < x->lamp_count; i++) {
        same = !strcmp(x->lamps[i].name, y->lamps[i].name) && x->lamps[i].channel == y->lamps[i].channel;
    }
    NEED(same, "two editions of level %d have other walls, lamps or profiles", number);
}

static void write_level(void *context, size_t number)
{
    Work *work = context;
    Read reads[EDITIONS];
    TilesBuild builds[EDITIONS];
    size_t count = 0;
    for (size_t e = 0; e < work->count; e++) {
        Read read = read_edition(&work->editions[e], (int)number);
        bool known = false;
        for (size_t b = 0; b < count; b++) {
            known = known || !strcmp(builds[b].source, read.build.source);
        }
        if (!known) {
            need_same_form(&read, count ? &reads[0] : &read, (int)number);
            builds[count] = read.build;
            reads[count++] = read;
        }
    }
    TilesInput input = reads[0].form;
    input.builds = builds;
    input.build_count = count;
    Bytes tiles = light_tiles_file(&input), air = light_air_file(&input);
    work->files[number][0] = (ZipFile){text("%04zu.air", number), air};
    work->files[number][1] = (ZipFile){text("%04zu.json", number), reads[0].profile};
    work->files[number][2] = (ZipFile){text("%04zu.tiles", number), tiles};
    work->lines[number] = text("%04zu: %zu builds, %zu walls, tiles %zu bytes, air %zu bytes", number, count, input.wall_count, tiles.size, air.size);
}

Bytes ragewars_light_files(const RageBake *bakes, size_t count, void (*tell)(const char *line))
{
    Work *work = mem(1, sizeof *work);
    NEED(count && count <= EDITIONS, "%zu is no number of editions", count);
    for (size_t i = 0; i < count; i++) {
        work->editions[i] = (Edition){game_open(bakes[i].game).files, game_open(bakes[i].light).files};
    }
    work->count = count;
    parallel(LEVELS, write_level, work);
    ZipFiles out = {0};
    for (size_t i = 0; i < LEVELS; i++) {
        tell(work->lines[i]);
        for (size_t k = 0; k < COUNT(work->files[i]); k++) {
            PUSH(&out, work->files[i][k]);
        }
    }
    return zip_write(&out);
}
