#include "core/pack.h"

#include <stdlib.h>

#include "disc/disc.h"
#include "core/assets.h"
#include "core/audit.h"
#include "core/catalog.h"
#include "core/progress.h"
#include "core/schema.h"
#include "core/sha256.h"

/* Folder, pack id, then the file. The game masks a mod that holds a file of another one, so every path carries the pack id. */
static const char PATH[] = "[a-z]+/[a-z0-9][a-z0-9_-]{0,63}(/[a-z0-9_-]([a-z0-9_.-]*[a-z0-9_-])?)+";

/* The folders and endings that the game reads, with its size limits in MiB. */
static const struct {
    const char *folder, *ending;
    size_t limit;
} LAYOUT[] = {
    {"images", ".png", 32}, {"images", ".txt", 1},  {"textures", ".png", 32}, {"textures", ".txt", 1}, {"data", ".json", 8},
    {"data", ".txt", 1},    {"data", ".bin", 32},   {"data", ".cfg", 1},      {"levels", ".json", 8},  {"levels", ".bin", 32},
    {"levels", ".glb", 64}, {"audio", ".wav", 64},  {"audio", ".mid", 4},     {"fonts", ".png", 32},   {"music", ".mid", 4},
    {"models", ".glb", 64},
};

Pack pack_new(const char *id, const Source *source, const char *converter, const char *version)
{
    return (Pack){.id = id, .source = source, .converter = converter, .version = version, .overlays = json_list()};
}

PackFile *pack_find(const Pack *pack, const char *path)
{
    for (size_t i = 0; i < pack->count; i++) {
        if (!strcmp(pack->items[i].path, path)) {
            return &pack->items[i];
        }
    }
    return nullptr;
}

Bytes pack_bytes(const Pack *pack, const char *path)
{
    const PackFile *file = pack_find(pack, path);
    NEED(file, "the pack holds no %s", path);
    return file->data;
}

Json *pack_json(const Pack *pack, const char *path) { return json_read(pack_bytes(pack, path), path); }

static bool ends(const char *value, const char *ending)
{
    size_t size = strlen(value), tail = strlen(ending);
    return size >= tail && !strcmp(value + size - tail, ending);
}

static size_t size_limit(const Pack *pack, const char *path)
{
    const char *owner = strchr(path, '/');
    if (!owner || strlen(path) > 255 || !pattern_fits(PATH, path) || strncmp(owner + 1, pack->id, strlen(pack->id)) ||
        owner[1 + strlen(pack->id)] != '/') {
        return 0;
    }
    for (size_t i = 0; i < COUNT(LAYOUT); i++) {
        size_t size = strlen(LAYOUT[i].folder);
        if ((size_t)(owner - path) == size && !strncmp(path, LAYOUT[i].folder, size) && ends(path, LAYOUT[i].ending)) {
            return LAYOUT[i].limit << 20;
        }
    }
    return 0;
}

void pack_add(Pack *pack, const char *path, Bytes data, Json *sources)
{
    size_t limit = size_limit(pack, path);
    NEED(limit, "%s: the game reads no such path, or it is not under the pack id %s", path, pack->id);
    NEED(!pack->finished && !pack_find(pack, path), "%s: the file exists or the pack is finished", path);
    NEED(data.size && data.size <= limit && sources->count, "%s: the file is empty, too large or has no source", path);
    if (ends(path, ".json")) {
        schema_check_file(path, data);
    }
    PUSH(pack, (PackFile){path, data, sources});
    pack->added++;
    tell(MOA_MODS_UNPACKING, path_name(path), pack->added, pack->added); /* how many there will be is not known */
}

void pack_add_from(Pack *pack, const char *path, Bytes data, Json *row)
{
    Json *sources = json_list();
    json_push(sources, row);
    pack_add(pack, path, data, sources);
}

void pack_share(Pack *pack, const char *path, Bytes data, Json *sources)
{
    const PackFile *held = pack_find(pack, path);
    if (!held || !same_bytes(held->data, data)) {
        pack_add(pack, path, data, sources);
    }
}

Json *pack_take(Pack *pack, const char *path)
{
    PackFile *file = pack_find(pack, path);
    if (!file) {
        return json_list();
    }
    Json *sources = file->sources;
    pack->count--;
    memmove(file, file + 1, (size_t)(pack->items + pack->count - file) * sizeof *file);
    return sources;
}

/* The lines of overlay.json. Each file is listed once and each listed file is unchanged. */
static const Json *read_index(const char *id, size_t *found)
{
    const char *folder = text("overlays/%s/", id), *path = text("%soverlay.json", folder);
    const Json *index = asset_json(path);
    schema_check(index, schema_load("modinstaller.overlay/1"), id);
    NEED(!strcmp(json_get_text(index, "pack"), id), "%s names another pack", path);
    const Json *files = json_get(index, "files");
    size_t held = 0;
    for (size_t i = 0; i < assets()->count; i++) {
        const char *name = assets()->items[i].name;
        if (strncmp(name, folder, strlen(folder)) || !strcmp(name, path)) {
            continue;
        }
        size_t listed = 0;
        for (size_t k = 0; k < files->count; k++) {
            listed += !strcmp(json_get_text(files->items[k], "file"), name + strlen(folder));
        }
        NEED(listed == 1, "%s lists %s %zu times and not once", path, name, listed);
        held++;
    }
    *found = held;
    return files;
}

/* An overlay of an arena writes into a level, or it is the sound catalog of one. */
static bool of_a_map(const char *id, const Json *entry)
{
    if (!strncmp(json_get_text(entry, "to"), "levels/", strlen("levels/"))) {
        return true;
    }
    if (strcmp(json_get_text(entry, "kind"), "cues")) {
        return false;
    }
    const Json *catalog = asset_json(text("overlays/%s/%s", id, json_get_text(entry, "file")));
    return !strcmp(json_get_text(json_get(catalog, "owner"), "kind"), "level");
}

Json *pack_overlays(const char *id)
{
    size_t held;
    const Json *files = read_index(id, &held);
    NEED(files->count == held, "the overlays of %s list a file that is not there", id);
    Json *out = json_list();
    for (size_t i = 0; i < files->count; i++) {
        if (MODINSTALLER_MAPS || !of_a_map(id, files->items[i])) {
            json_push(out, files->items[i]);
        }
    }
    return out;
}

void pack_apply_overlays(Pack *pack, const Handler *handlers, size_t count)
{
    const Json *files = pack_overlays(pack->id);
    for (size_t i = 0; i < files->count; i++) {
        const Json *entry = files->items[i], *base = json_get(entry, "base");
        const char *file = json_get_text(entry, "file"), *kind = json_get_text(entry, "kind");
        const char *path = text("overlays/%s/%s", pack->id, file), *digest = json_get_text(entry, "sha256");
        Overlay overlay = {.file = file, .to = json_get_text(entry, "to"), .base = json_get_text(base, "path"),
                           .data = asset(path), .row = JSON_NEW({"overlay", json_text(path)})};
        NEED(!strcmp(sha256_text(overlay.data), digest), "%s: the overlay changed after it was listed", file);
        const PackFile *under = pack_find(pack, overlay.base);
        const char *have = !strcmp(overlay.base, "source") ? pack->source->sha256
                                                           : sha256_text(under ? under->data : (Bytes){0});
        const char *want = json_get_text(base, "sha256");
        /* The digest of the base holds the author to the reference image. An edition with other rounding has a base of its own. */
        const Edition *edition = pack->source->edition;
        NEED(!strcmp(have, want) || (edition && edition->apart && !strcmp(kind, "clip-patch")), "%s: made for %s %s, and this one is %s", file, overlay.base, want, have);
        const char *target = strrchr(overlay.to, '/') + 1;
        const Handler *handler = nullptr;
        for (size_t k = 0; k < count; k++) {
            if (!strcmp(handlers[k].kind, kind) && (!handlers[k].target || !strcmp(handlers[k].target, target))) {
                handler = &handlers[k];
            }
        }
        if (!strcmp(kind, "place")) {
            pack_add_from(pack, overlay.to, overlay.data, overlay.row);
        } else {
            NEED(handler, "%s: no handler applies the kind %s to %s", file, kind, target);
            handler->apply(pack, &overlay);
        }
        json_push(pack->overlays, JSON_NEW({"path", json_text(path)}, {"sha256", json_text(digest)}));
    }
}

static void check_items(const Pack *pack, const Json *content)
{
    const char *pickups = text("data/%s/pickups.json", pack->id);
    for (size_t i = 0; i < pack->count; i++) {
        const char *path = pack->items[i].path;
        NEED(strcmp(path, pickups) && !ends(path, "/weapon.json"), "%s belongs to a weapon or a pickup, and this build makes none", path);
    }
    NEED(!json_get(content, "weapons")->count, "the pack %s lists a weapon, and this build makes none", pack->id);
}

static void check_maps(const Pack *pack, const Json *content)
{
    const char *music = text("data/%s/music.bin", pack->id), *views = text("images/%s/levels/", pack->id);
    for (size_t i = 0; i < pack->count; i++) {
        const char *path = pack->items[i].path;
        NEED(strncmp(path, "levels/", strlen("levels/")) && strncmp(path, "music/", strlen("music/")) && strcmp(path, music) &&
                 strncmp(path, views, strlen(views)),
             "%s belongs to a map, and this build makes none", path);
    }
    NEED(!json_get(content, "arenas")->count, "the pack %s lists an arena, and this build makes none", pack->id);
}

void pack_check_scope(const Pack *pack)
{
    const Json *content = json_get(pack_json(pack, text("data/%s/pack.json", pack->id)), "content");
    if (!MODINSTALLER_ITEMS) {
        check_items(pack, content);
    }
    if (!MODINSTALLER_MAPS) {
        check_maps(pack, content);
    }
}

static int by_path(const void *a, const void *b)
{
    const PackFile *x = a, *y = b;
    return strcmp(x->path, y->path);
}

static PackFile *sorted(const Pack *pack)
{
    PackFile *out = mem(pack->count, sizeof *out);
    memcpy(out, pack->items, pack->count * sizeof *out);
    qsort(out, pack->count, sizeof *out, by_path);
    return out;
}

bool pack_is_stored(const char *path)
{
    return pattern_fits("(textures/[a-z0-9_-]+/pictures|models/[a-z0-9_-]+/shapes|audio/[a-z0-9_-]+/(sfx|instruments)|data/[a-z0-9_-]+/figures)/.*|"
                        "data/[a-z0-9_-]+/(pictures|shapes|sounds|figures)\\.json", path);
}

void pack_finish(Pack *pack)
{
    NEED(pack->count, "the pack holds no file");
    const PackFile *files = sorted(pack);
    Json *listed = json_object_of(nullptr, 0);
    Sha256 tree, canonical;
    sha256_start(&tree);
    sha256_start(&canonical);
    for (size_t i = 0; i < pack->count; i++) {
        const PackFile *file = &files[i];
        if (ends(file->path, ".json")) {
            schema_check_file(file->path, file->data); /* an overlay may have rewritten it after it was added */
        }
        Sha256 hash;
        uint8_t digest[32];
        sha256_start(&hash);
        sha256_add(&hash, file->data.data, file->data.size);
        sha256_end(&hash, digest);
        sha256_add(&tree, file->path, strlen(file->path) + 1);
        tell(MOA_MODS_INDEXING, nullptr, i + 1, pack->count);
        sha256_add(&tree, digest, sizeof digest);
        if (!pack_is_stored(file->path)) {
            sha256_add(&canonical, file->path, strlen(file->path) + 1);
            sha256_add(&canonical, digest, sizeof digest);
        }
        json_set(listed, file->path, JSON_NEW({"sha256", json_text(hex_text(digest))}, {"sources", file->sources}));
    }
    uint8_t digest[32], read[32];
    sha256_end(&tree, digest);
    sha256_end(&canonical, read);
    Json *manifest = JSON_NEW(
        {"schema", json_text("modinstaller.extract-manifest/1")},
        {"converter", JSON_NEW({"name", json_text(pack->converter)}, {"version", json_text(pack->version)},
                               {"build", json_text(installer_build)})},
        {"source", pack->source->identity}, {"overlays", pack->overlays}, {"output_sha256", json_text(hex_text(digest))},
        {"canonical_sha256", json_text(hex_text(read))},
        {"files", listed});
    pack_add_from(pack, text("data/%s/extract-manifest.json", pack->id), json_write(manifest, false),
                  JSON_NEW({"made", json_text("manifest")}));
    pack->finished = true;
}

Bytes pack_archive(const Pack *pack)
{
    NEED(pack->finished, "the pack is not finished");
    const PackFile *files = sorted(pack);
    ZipFiles out = {0};
    for (size_t i = 0; i < pack->count; i++) {
        PUSH(&out, (ZipFile){files[i].path, files[i].data});
    }
    return zip_write(&out);
}

const Edition *edition_find(const Converter *converter, const char *sha256)
{
    for (size_t i = 0; i < converter->edition_count; i++) {
        if (!strcmp(converter->editions[i].sha256, sha256)) {
            return &converter->editions[i];
        }
    }
    return nullptr;
}

const Edition *edition_known(const Converter *converter, const char *key)
{
    for (size_t i = 0; i < converter->edition_count; i++) {
        const Edition *edition = &converter->editions[i];
        if (!strcmp(edition->mark ? edition->mark : edition->sha256, key)) {
            return edition;
        }
    }
    return nullptr;
}

const Edition *release_booted(const Converter *converter, const char *boot)
{
    for (size_t i = 0; boot && i < converter->release_count; i++) {
        const char *serial = converter->releases[i].serial; /* SLUS-20946 */
        if (!strcmp(boot, text("%.4s_%.3s.%s", serial, serial + 5, serial + 8))) {
            return &converter->releases[i];
        }
    }
    return nullptr;
}

/* The release of a disc that no edition lists. A listed disc whose sectors differ is a damaged dump and not another release. */
static const Edition *release_of(const Converter *converter, const Source *source)
{
    const Disc *disc = source->disc;
    if (!disc || !converter->release_count) {
        return nullptr;
    }
    const Edition *release = release_booted(converter, disc_boot(disc));
    return release && !edition_known(converter, disc_mark(disc)) ? release : nullptr;
}

/* Reads an image and names its edition. */
static Source read_edition(const Converter *converter, const char *path)
{
    Source out = converter->read(path);
    out.edition = edition_find(converter, out.sha256);
    out.edition = out.edition ? out.edition : release_of(converter, &out);
    NEED(out.edition, "this is no good dump of %s. Its SHA-256 is %s", converter->title, out.sha256);
    NEED(!out.edition->refusal, "%s", out.edition->refusal);
    out.sha256 = converter->editions[0].sha256;
    return out;
}

static Pack converted(const Converter *converter, const Source *source)
{
    Pack out = pack_new(converter->id, source, converter->id, converter->version);
    pictures_of(source->edition);
    converter->convert(&out);
    return out;
}

Bytes pack_ground(const Converter *converter, const char *source_path)
{
    Source source = read_edition(converter, source_path);
    Pack pack = converted(converter, &source);
    pack_finish(&pack);
    return pack_archive(&pack);
}

Bytes pack_build(const Converter *converter, const char *source_path)
{
    Source source = read_edition(converter, source_path);
    Pack pack = converted(converter, &source);
    const AuditFigures figures = audit_figures(&pack);
    pack_apply_overlays(&pack, converter->handlers, converter->handler_count);
    catalog_check(&pack);
    pack_check_scope(&pack);
    audit_moves(&pack);
    audit_check(&pack, &figures, converter->audit);
    pack_finish(&pack);
    return pack_archive(&pack);
}

Json *pack_audit(const Converter *converter, const char *source_path)
{
    Source source = read_edition(converter, source_path);
    Pack pack = converted(converter, &source);
    const AuditFigures figures = audit_figures(&pack);
    pack_apply_overlays(&pack, converter->handlers, converter->handler_count);
    return audit_report(&pack, &figures);
}
