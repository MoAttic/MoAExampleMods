#include "core/cues.h"

#include "core/schema.h"

static const char *const FALLOFFS[] = {"steep", "square", "plain", "none", "silent"};
static const char *const CHARACTER[] = {"footstep", "jump", "land", "shoot", "pain", "death", "gib", "idle", "select", "swim",
                                        "splash"};
static const char *const LEVEL[] = {"ambient", "water", "door", "lift", "portal", "pickup", "hazard"};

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
    schema_check(catalog, schema_load("cues"), "catalog");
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

void cues_apply(Pack *pack, const Overlay *overlay, CueFinder find)
{
    const char *path = text("data/%s/cue-table.json", pack->id);
    NEED(!strcmp(overlay->to, path), "a cue catalog of %s goes to %s", pack->id, path);
    const Json *catalog = json_read(overlay->data, overlay->file);
    check_catalog(catalog, pack);
    const Json *made = pack_find(pack, path) ? pack_json(pack, path) : nullptr;
    Json *owners = made ? json_get(made, "owners") : json_list(), *rows = made ? json_get(made, "cues") : json_list();
    Json *owner = json_get(catalog, "owner");
    const char *id = json_get_text(owner, "id");
    for (size_t i = 0; i < owners->count; i++) {
        NEED(!json_equal(json_get(owners->items[i], "owner"), owner), "two catalogs for %s", id);
    }
    json_push(owners, JSON_NEW({"owner", owner}, {"missing", json_get(catalog, "missing")}));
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
    Json *sources = pack_take(pack, path);
    json_push(sources, overlay->row);
    Json *table = JSON_NEW({"schema", json_text("motech.cues/1")}, {"pack", json_text(pack->id)}, {"owners", owners},
                           {"cues", rows});
    pack_add(pack, path, json_write(table, false), sources);
}
