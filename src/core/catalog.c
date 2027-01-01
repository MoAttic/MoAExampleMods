#include "core/catalog.h"

#include "core/ammo_pool.h"
#include "core/gibs.h"
#include "core/pickup.h"
#include "core/weapon.h"

size_t layout_slot(const Layout *layout, const char *name)
{
    for (size_t i = 0; i < COUNT(layout->slots) && layout->slots[i].name; i++) {
        if (!strcmp(layout->slots[i].name, name)) {
            return layout->slots[i].slot;
        }
    }
    fail("the layout of %s names no bank %s", layout->pack, name);
}

Span layout_span(const Layout *layout, const Source *source, const char *name)
{
    NEED(!strcmp(source->sha256, layout->sha256), "the layout of %s is made for another cartridge", layout->pack);
    Spans root = spans(source->data, source_place(source, layout->root));
    return span_at(&root, layout_slot(layout, name), "bank");
}

Spans layout_bank(const Layout *layout, const Source *source, const char *name)
{
    Spans out = spans(source->data, layout_span(layout, source, name).start);
    const Edition *edition = source->edition;
    if (!edition || !edition->pictures || strcmp(name, "pictures") != 0) {
        return out;
    }
    /* In the numbers of the reference image. A picture that this one lacks has no bytes. */
    Spans named = {.items = mem((size_t)edition->picture_count + out.count, sizeof *named.items), .count = (size_t)edition->picture_count};
    for (size_t i = 0; i < out.count; i++) {
        const size_t number = (size_t)picture_number((int)i);
        named.items[number] = out.items[i];
        named.count = number < named.count ? named.count : number + 1;
    }
    return named;
}

/* A copy of a set in which the word of a mend is that of the reference image. */
static Bytes mended(Bytes data, const Mend *mend, size_t depth)
{
    data = plain(data);
    if (depth == mend->depth) {
        uint8_t *out = mem(data.size, 1);
        memcpy(out, data.data, data.size);
        const uint32_t word = be32(data, mend->at) ^ mend->flip;
        for (size_t i = 0; i < 4; i++) {
            out[mend->at + i] = (uint8_t)(word >> (24 - 8 * i));
        }
        return (Bytes){out, data.size};
    }
    BytesList parts = members(data);
    (void)member(&parts, mend->path[depth]);
    parts.items[mend->path[depth]] = mended(parts.items[mend->path[depth]], mend, depth + 1);
    Buffer out = {0};
    size_t at = 8 + 4 * parts.count;
    put_be32(&out, (uint32_t)parts.count);
    put_be32(&out, (uint32_t)at);
    for (size_t i = 0; i < parts.count; i++) {
        at += parts.items[i].size;
        put_be32(&out, (uint32_t)at);
    }
    for (size_t i = 0; i < parts.count; i++) {
        put_bytes(&out, parts.items[i]);
    }
    return bytes_of(&out);
}

BytesList object_parts(const Source *source, Span span, int reference)
{
    Bytes data = cut(source->data, span.start, span.end);
    const Edition *edition = source->edition;
    for (size_t i = 0; edition && i < edition->mend_count; i++) {
        if (edition->mends[i].object == reference) {
            data = mended(data, &edition->mends[i], 0);
        }
    }
    return members(data);
}

static const char *listing_path(const Pack *pack) { return text("data/%s/pack.json", pack->id); }

static Json *track_row(const Track *track)
{
    return JSON_NEW({"path", json_text(track->path)}, {"gain", json_float(track->gain)}, {"fade_ms", json_int(track->fade_ms)});
}

static Json *entry_row(const char *id, const char *title, size_t order)
{
    return JSON_NEW({"id", json_text(id)}, {"title", json_text(title)}, {"order", json_int((int64_t)order)});
}

static Json *fighter_row(const Fighter *fighter, size_t order)
{
    Json *row = entry_row(fighter->id, fighter->title, order);
    json_set(row, "model", json_text(fighter->model));
    json_set(row, "moves", json_texts(fighter->moves.items, fighter->moves.count));
    if (fighter->preview) {
        const Preview *view = fighter->preview;
        json_set(row, "preview", JSON_NEW({"yaw", json_tidy(view->yaw)}, {"zoom", json_tidy(view->zoom)},
                                          {"right", json_tidy(view->right)}, {"up", json_tidy(view->up)}));
    }
    if (fighter->portrait) {
        json_set(row, "portrait", json_text(fighter->portrait));
    }
    if (fighter->preview_model) {
        json_set(row, "preview_model", json_text(fighter->preview_model));
    }
    if (fighter->preview_clips) {
        json_set(row, "preview_clips", json_text(fighter->preview_clips));
    }
    return row;
}

static Json *arena_row(const Arena *arena, size_t order)
{
    static const char *const modes[] = {"frag"};
    Json *row = entry_row(arena->id, arena->title, order);
    json_set(row, "level", json_text(arena->level));
    json_set(row, "modes", json_texts(modes, COUNT(modes)));
    if (arena->portrait) {
        json_set(row, "portrait", json_text(arena->portrait));
    }
    if (arena->music.count) {
        Json *music = json_list();
        for (size_t i = 0; i < arena->music.count; i++) {
            json_push(music, track_row(&arena->music.items[i]));
        }
        json_set(row, "music", music);
    }
    return row;
}

/* Adds the sources of a file that an entry names, each once. */
static void add_sources(Json *out, const Pack *pack, const char *path)
{
    const PackFile *file = pack_find(pack, path);
    NEED(file, "pack.json names %s, which the pack does not hold", path);
    for (size_t i = 0; i < file->sources->count; i++) {
        json_push_once(out, file->sources->items[i]);
    }
}

void catalog_add(Pack *pack, const char *kind, const char *title, const Fighter *fighters, size_t count, const Arenas *arenas)
{
    Json *characters = json_list(), *places = json_list(), *sources = json_list();
    for (size_t i = 0; i < count; i++) {
        json_push(characters, fighter_row(&fighters[i], i));
        add_sources(sources, pack, fighters[i].model);
    }
    for (size_t i = 0; i < arenas->count; i++) {
        json_push(places, arena_row(&arenas->items[i], i));
        add_sources(sources, pack, arenas->items[i].level);
    }
    Json *listing = JSON_NEW({"schema", json_text("motech.pack/1")}, {"id", json_text(pack->id)}, {"kind", json_text(kind)},
                             {"title", json_text(title)},
                             {"content", JSON_NEW({"characters", characters}, {"arenas", places}, {"weapons", json_list()},
                                                  {"ammo_pools", json_list()})});
    pack_add(pack, listing_path(pack), json_write(listing, false), sources);
}

void catalog_add_weapons(Pack *pack, const WeaponEntries *weapons)
{
    const char *path = listing_path(pack);
    Json *listing = pack_json(pack, path), *content = json_get(listing, "content"), *list = json_get(content, "weapons");
    Json *sources = pack_take(pack, path);
    NEED(!list->count, "%s lists its weapons twice", path);
    const char **used = (const char **)mem(weapons->count, 2 * sizeof *used);
    for (size_t i = 0; i < weapons->count; i++) {
        const WeaponEntry *weapon = &weapons->items[i];
        Json *row = entry_row(weapon->id, weapon->title, i);
        json_set(row, "weapon", json_text(weapon->path));
        json_push(list, row);
        add_sources(sources, pack, weapon->path);
        used[2 * i] = weapon->pool;
        used[2 * i + 1] = weapon->alt_pool ? weapon->alt_pool : "none";
    }
    json_set(content, "ammo_pools", ammo_pool_rows(used, 2 * weapons->count));
    pack_add(pack, path, json_write(listing, false), sources);
}

static Json *clip_names(const Pack *pack, const char *fighter)
{
    const Json *clips = json_get(pack_json(pack, text("data/%s/%s/clips.json", pack->id, fighter)), "clips");
    Json *out = json_list();
    for (size_t i = 0; i < clips->count; i++) {
        json_push(out, json_get(clips->items[i], "name"));
    }
    return out;
}

void catalog_refresh_moves(Pack *pack, const char *fighter)
{
    const char *path = listing_path(pack);
    Json *listing = pack_json(pack, path), *characters = json_get(json_get(listing, "content"), "characters");
    for (size_t i = 0; i < characters->count; i++) {
        if (!strcmp(json_get_text(characters->items[i], "id"), fighter)) {
            json_set(characters->items[i], "moves", clip_names(pack, fighter));
            pack_find(pack, path)->data = json_write(listing, false);
            return;
        }
    }
    fail("%s names no fighter %s", path, fighter);
}

void catalog_offer_flag(Pack *pack, const char *level)
{
    static const char *const modes[] = {"frag", "flag"};
    const char *path = listing_path(pack);
    Json *listing = pack_json(pack, path), *arenas = json_get(json_get(listing, "content"), "arenas");
    for (size_t i = 0; i < arenas->count; i++) {
        if (!strcmp(json_get_text(arenas->items[i], "level"), level)) {
            json_set(arenas->items[i], "modes", json_texts(modes, COUNT(modes)));
            pack_find(pack, path)->data = json_write(listing, false);
            return;
        }
    }
    fail("%s names no arena of %s", path, level);
}

static void check_unique(const Json *entries, const char *key, const char *name)
{
    for (size_t i = 0; i < entries->count; i++) {
        for (size_t k = 0; k < i; k++) {
            NEED(!json_equal(json_get(entries->items[i], key), json_get(entries->items[k], key)),
                 "pack.json: two %s share one %s", name, key);
        }
    }
}

static void check_held(const Pack *pack, const char *id, const char *path)
{
    NEED(pack_find(pack, path), "pack.json: %s names %s, which the pack does not hold", id, path);
}

/* A preview has files that the pack holds, and its clips move a model of its own. */
static void check_preview(const Pack *pack, const Json *entry, const char *id)
{
    static const char *const files[] = {"preview_model", "preview_clips"};
    NEED(!json_find(entry, files[1]) || json_find(entry, files[0]), "pack.json: %s has %s and no %s", id, files[1], files[0]);
    for (size_t i = 0; i < COUNT(files); i++) {
        if (json_find(entry, files[i])) {
            check_held(pack, id, json_get_text(entry, files[i]));
        }
    }
}

static void check_moves(const Pack *pack, const Json *entry, const char *id)
{
    const Json *moves = json_get(entry, "moves");
    NEED(json_equal(moves, clip_names(pack, id)), "pack.json: the moves of %s are not the names of its clips.json", id);
    for (size_t i = 0; i < moves->count; i++) {
        for (size_t k = 0; k < i; k++) {
            NEED(!json_equal(moves->items[i], moves->items[k]), "pack.json: the moves of %s name one twice", id);
        }
    }
}

void catalog_check(const Pack *pack)
{
    static const struct {
        const char *list, *main;
    } lists[] = {{"characters", "model"}, {"arenas", "level"}, {"weapons", "weapon"}};
    const Json *content = json_get(pack_json(pack, listing_path(pack)), "content"), *pools = json_get(content, "ammo_pools");
    size_t weapons = json_get(content, "weapons")->count;
    const char **used = (const char **)mem(weapons, 2 * sizeof *used);
    check_unique(pools, "id", "ammo_pools");
    for (size_t i = 0; i < COUNT(lists); i++) {
        const Json *entries = json_get(content, lists[i].list);
        check_unique(entries, "id", lists[i].list);
        check_unique(entries, "order", lists[i].list);
        for (size_t k = 0; k < entries->count; k++) {
            const Json *entry = entries->items[k], *music = json_find(entry, "music");
            const char *id = json_get_text(entry, "id");
            check_held(pack, id, json_get_text(entry, lists[i].main));
            if (json_find(entry, "portrait")) {
                check_held(pack, id, json_get_text(entry, "portrait"));
            }
            for (size_t n = 0; music && n < music->count; n++) {
                check_held(pack, id, json_get_text(music->items[n], "path"));
                check_held(pack, id, text("data/%s/music.bin", pack->id));
            }
            if (!strcmp(lists[i].list, "characters")) {
                check_moves(pack, entry, id);
                check_preview(pack, entry, id);
            }
            if (!strcmp(lists[i].list, "weapons")) {
                const char *path = json_get_text(entry, "weapon");
                NEED(!strcmp(path, text("data/%s/%s/weapon.json", pack->id, id)), "pack.json: the weapon %s stands at %s", id, path);
                weapon_check(pack, pools, id, path, used + 2 * k);
            }
        }
    }
    gibs_check(pack);
    pickups_check(pack);
    ammo_pools_check(pools, used, 2 * weapons);
}
