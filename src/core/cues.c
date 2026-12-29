#include "core/cues.h"

#include "core/schema.h"

static const char *const FALLOFFS[] = {"steep", "square", "plain", "none", "silent"};
static const char *const CHARACTER[] = {"footstep", "jump", "land", "swim", "splash", "pain", "death", "gib", "select", "attack"};
static const char QUIP[] = "quip"; /* the one cue that a character may leave out unnamed */
static const char *const LEVEL[] = {"ambient", "water", "door", "lift", "portal", "pickup", "hazard"};
static const char *const WEAPON[] = {"raise", "lower", "fire", "alt_fire", "reload", "empty", "charge", "spin_up", "flight", "impact",
                                     "explode", "pickup"};

static size_t times(const Json *list, const char *key, const char *cue)
{
    size_t out = 0;
    for (size_t i = 0; i < list->count; i++) {
        out += !strcmp(key ? json_get_text(list->items[i], key) : list->items[i]->text, cue);
    }
    return out;
}

/* The catalog names each cue of its owner, either with sounds or once as missing. */
static void check_catalog(const Json *catalog, const Pack *pack)
{
    schema_check(catalog, schema_load("modinstaller.cues/1"), "catalog");
    const Json *owner = json_get(catalog, "owner"), *cues = json_get(catalog, "cues"), *missing = json_get(catalog, "missing");
    const char *id = json_get_text(owner, "id"), *kind = json_get_text(owner, "kind");
    NEED(!strcmp(json_get_text(catalog, "source_sha256"), pack->source->sha256), "the catalog of %s was made for another source",
         id);
    bool level = !strcmp(kind, "level");
    const char *const *all = level ? LEVEL : CHARACTER;
    size_t count = level ? COUNT(LEVEL) : COUNT(CHARACTER), known = 0;
    for (size_t i = 0; i < count; i++) {
        size_t used = times(cues, "cue", all[i]), left = times(missing, nullptr, all[i]);
        NEED(used ? !left : left == 1, "the catalog of %s does not name the cue %s once", id, all[i]);
        known += used + left;
    }
    size_t quips = times(cues, "cue", QUIP);
    NEED(!json_find(catalog, QUIP) == !quips && (!quips || !level), "the catalog of %s needs a quip with its lines or neither", id);
    known += quips;
    NEED(known == cues->count + missing->count, "the catalog of %s names a cue that no %s has", id, kind);
}

static Json *cue_row(const Json *cue, Json *owner, const CueSound *sound)
{
    static const char *const kept[] = {"cue", "pick", "gain", "tag"};
    Json *row = JSON_NEW({"owner", owner}, {"path", json_text(sound->path)},
                         {"falloff", json_int(text_index(FALLOFFS, COUNT(FALLOFFS), json_get_text(cue, "falloff")))},
                         {"loop", json_bool(sound->loops)}, {"cents", json_int(sound->cents)},
                         {"loop_start", json_int(sound->loops ? sound->loop_start : 0)},
                         {"loop_end", json_int(sound->loops ? sound->loop_end : 0)},
                         {"swing_base", json_int(sound->swing_base)}, {"swing_reach", json_int(sound->swing_reach)});
    for (size_t i = 0; i < COUNT(kept); i++) {
        Json *value = json_find(cue, kept[i]);
        if (value) {
            json_set(row, kept[i], value);
        }
    }
    return row;
}

static const char *table_path(const Pack *pack) { return text("data/%s/cues.json", pack->id); }

/* The cue table of the pack with one more owner. quip is null for one that never says any. rows gets its list of cues. */
static Json *open_table(const Pack *pack, Json *owner, Json *missing, Json *quip, Json **rows)
{
    const char *path = table_path(pack), *id = json_get_text(owner, "id");
    const Json *made = pack_find(pack, path) ? pack_json(pack, path) : nullptr;
    Json *owners = made ? json_get(made, "owners") : json_list();
    *rows = made ? json_get(made, "cues") : json_list();
    for (size_t i = 0; i < owners->count; i++) {
        NEED(!json_equal(json_get(owners->items[i], "owner"), owner), "two catalogs for %s", id);
    }
    Json *entry = JSON_NEW({"owner", owner}, {"missing", missing});
    if (quip) {
        json_set(entry, QUIP, quip);
    }
    json_push(owners, entry);
    return JSON_NEW({"schema", json_text("motech.cues/1")}, {"pack", json_text(pack->id)}, {"owners", owners}, {"cues", *rows});
}

/* Puts the table back into the pack with its earlier sources and the new ones. */
static void close_table(Pack *pack, const Json *table, const Json *sources)
{
    Json *all = pack_take(pack, table_path(pack));
    for (size_t i = 0; i < sources->count; i++) {
        bool held = false;
        for (size_t k = 0; k < all->count; k++) {
            held = held || json_equal(all->items[k], sources->items[i]);
        }
        if (!held) {
            json_push(all, sources->items[i]);
        }
    }
    pack_add(pack, table_path(pack), json_write(table, false), all);
}

void cues_add(Pack *pack, Json *owner, const CueWishes *wishes, CueFinder find, const Json *sources)
{
    Json *missing = json_list(), *rows, *table = open_table(pack, owner, missing, nullptr, &rows);
    size_t known = 0;
    for (size_t n = 0; n < COUNT(WEAPON); n++) {
        size_t before = rows->count;
        for (size_t i = 0; i < wishes->count; i++) {
            if (strcmp(wishes->items[i].cue, WEAPON[n])) {
                continue;
            }
            known++;
            Json *cue = JSON_NEW({"cue", json_text(WEAPON[n])}, {"pick", json_text("random")}, {"gain", json_float(1)},
                                 {"falloff", json_text(wishes->items[i].near ? "steep" : "plain")});
            CueSounds sounds = find(pack, wishes->items[i].number);
            for (size_t k = 0; k < sounds.count; k++) {
                json_push(rows, cue_row(cue, owner, &sounds.items[k]));
            }
        }
        if (rows->count == before) {
            json_push(missing, json_text(WEAPON[n]));
        }
    }
    NEED(known == wishes->count, "%s names a cue that no weapon has", json_get_text(owner, "id"));
    close_table(pack, table, sources);
}

void cues_apply(Pack *pack, const Overlay *overlay, CueFinder find)
{
    NEED(!strcmp(overlay->to, table_path(pack)), "a cue catalog of %s goes to %s", pack->id, table_path(pack));
    const Json *catalog = json_read(overlay->data, overlay->file);
    check_catalog(catalog, pack);
    Json *owner = json_get(catalog, "owner"), *rows, *table = open_table(pack, owner, json_get(catalog, "missing"), json_find(catalog, QUIP), &rows);
    const char *id = json_get_text(owner, "id");
    const Json *cues = json_get(catalog, "cues");
    for (size_t i = 0; i < cues->count; i++) {
        const Json *cue = cues->items[i], *from = json_get(cue, "source");
        NEED(!strcmp(json_get_text(from, "bank"), "sfx"), "%s: a cue names the unknown bank %s", id, json_get_text(from, "bank"));
        int64_t number = json_get_int(from, "key");
        CueSounds sounds = find(pack, number);
        NEED(sounds.count, "%s: the sound number %lld plays nothing", id, (long long)number);
        for (size_t k = 0; k < sounds.count; k++) {
            json_push(rows, cue_row(cue, owner, &sounds.items[k]));
        }
    }
    Json *sources = json_list();
    json_push(sources, overlay->row);
    close_table(pack, table, sources);
}
