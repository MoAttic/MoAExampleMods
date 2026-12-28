/* The pack of the baked light. */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "core/assets.h"
#include "core/sha256.h"
#include "games/ragewars/ragewars.h"

static const char PROFILES[] = "profiles/ragewars/";
/* The box of stars round a level. */
static const char *const STARS[] = {"textures/world/5c2949768ad30496_bdcb2d5d0a3572ff.png"};

static int by_name(const void *a, const void *b)
{
    const ZipFile *x = a, *y = b;
    return strcmp(x->name, y->name);
}

GamePack game_open(Bytes archive)
{
    GamePack out = {.files = zip_read(archive), .read = json_object_of(nullptr, 0)};
    qsort(out.files.items, out.files.count, sizeof *out.files.items, by_name);
    return out;
}

Bytes game_file(GamePack *pack, const char *path)
{
    const ZipFile *found = pack->files.count ? bsearch(&(ZipFile){.name = path}, pack->files.items, pack->files.count,
                                                       sizeof *pack->files.items, by_name)
                                             : nullptr;
    NEED(found, "the pack of the game holds no %s", path);
    if (!json_find(pack->read, path)) {
        json_set(pack->read, path, json_text(sha256_text(found->data)));
    }
    return found->data;
}

/* The numbers of the levels that have a profile, in order. */
static Ints levels(void)
{
    Ints out = {0};
    for (size_t i = 0; i < assets()->count; i++) {
        const char *name = assets()->items[i].name;
        if (!strncmp(name, PROFILES, strlen(PROFILES))) {
            PUSH(&out, (int)strtol(name + strlen(PROFILES), nullptr, 10));
        }
    }
    NEED(out.count, "no level has a light profile");
    return out;
}

static double seconds(void)
{
    struct timespec now;
    NEED(timespec_get(&now, TIME_UTC) == TIME_UTC, "the clock cannot be read");
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* The files of one level, as an archive. */
static Bytes bake_level(const ZipFiles *files, bool tiles, int number, void (*tell)(const char *line))
{
    double began = seconds();
    GamePack pack = {.files = *files, .read = json_object_of(nullptr, 0)};
    RageLevel joined = rage_level(&pack, number);
    LightLevel level = {.built = tiles ? text("levels/%04d/scene_index.bin", number) : nullptr, .name = text("ragewars:%04d", number),
                        .base = text(tiles ? "%04d" : "levels/ragewars-light/%04d", number),
                        .texture = text("textures/ragewars-light/%04d", number), .profile = asset_json(text("%s%04d.json", PROFILES, number)),
                        .scene = joined.scene, .pieces = joined.pieces, .old = joined.old, .sources = pack.read, .far = STARS,
                        .far_count = COUNT(STARS)};
    LightReport report;
    ZipFiles made = light_level_bake(&level, &report);
    Bytes out = zip_write(&made);
    tell(text("%s: %zu x %zu texels, %zu of %zu probes, key to fill %.3f, floor %.4f, exposure %.4f, %zu bytes, %.2f s", level.name,
              report.width, report.height, report.valid_probes, report.probes, report.key_to_fill, report.floor, report.exposure, out.size,
              seconds() - began));
    return out;
}

Bytes ragewars_light(Bytes game, bool tiles, Ints numbers, void (*tell)(const char *line))
{
    GamePack pack = game_open(game);
    numbers = numbers.count ? numbers : levels();
    ZipFiles all = {0};
    for (size_t i = 0; i < numbers.count; i++) {
        /* A level takes a few hundred megabytes, so each gives its memory back. What was read of the assets lies in it too. */
        assets_forget();
        MemMark mark = mem_mark();
        Bytes made = bake_level(&pack.files, tiles, numbers.items[i], tell);
        assets_forget();
        ZipFiles files = zip_read(mem_free_but(mark, made));
        for (size_t k = 0; k < files.count; k++) {
            PUSH(&all, files.items[k]);
        }
    }
    NEED(all.count, "no level was baked");
    qsort(all.items, all.count, sizeof *all.items, by_name);
    return zip_write(&all);
}
