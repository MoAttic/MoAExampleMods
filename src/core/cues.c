#include "core/cues.h"

#include "core/files.h"
#include "core/loudness.h"
#include "core/schema.h"

static const char *const FALLOFFS[] = {"steep", "square", "plain", "none", "silent"};
static const char *const CHARACTER[] = {"footstep", "jump", "land", "swim", "splash", "pain", "death", "gib", "select", "attack"};
static const char QUIP[] = "quip"; /* the member that says how often a character speaks */
static const char *const SPOKEN[] = {"quip", "enemy_spot"}; /* the cues that a character may leave out unnamed */
static const char *const LEVEL[] = {"ambient", "water", "door", "lift", "portal", "pickup", "hazard"};
static const char *const WEAPON[] = {"raise", "lower", "fire", "alt_fire", "reload", "empty", "charge", "spin_up", "flight", "impact",
                                     "explode", "pickup"};
static const char *const PICKUP[] = {"pickup", "announce", "respawn"};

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
    size_t lines = 0;
    for (size_t i = 0; i < COUNT(SPOKEN); i++) {
        lines += times(cues, "cue", SPOKEN[i]);
    }
    NEED(!json_find(catalog, QUIP) == !lines && (!lines || !level), "the catalog of %s needs a quip with its lines or neither", id);
    known += lines;
    NEED(known == cues->count + missing->count, "the catalog of %s names a cue that no %s has", id, kind);
}

/* The file of a sound at the loudness of its cue. A sound that cues of two kinds play has a file for each. */
static const char *file_of(Pack *pack, const char *cue, const CueSound *sound)
{
    Loudness kind = loudness_kind(cue);
    const char *path = text("audio/%s/%s/%s.wav", pack->id, loudness_name(kind), sound->name);
    if (!pack_find(pack, path)) {
        const int16_t *samples = loudness_fit(sound->samples, sound->count, sound->rate, kind);
        pack_add(pack, path, wav_write(samples, sound->count, sound->rate), sound->sources);
    }
    return path;
}

static Json *cue_row(Pack *pack, const Json *cue, Json *owner, const CueSound *sound, bool near)
{
    NEED(sound->falloff, "the sound %s has no falloff", sound->name);
    static const char *const kept[] = {"cue", "pick", "gain", "tag"};
    Json *row = JSON_NEW({"owner", owner}, {"path", json_text(file_of(pack, json_get_text(cue, "cue"), sound))},
                         {"falloff", json_int(text_index(FALLOFFS, COUNT(FALLOFFS), near ? "steep" : sound->falloff))},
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

/* The cue table of a pack under work. */
typedef struct {
    Json *owners, *rows;
} CueTable;

static CueTable open_table(const Pack *pack)
{
    const char *path = table_path(pack);
    const Json *made = pack_find(pack, path) ? pack_json(pack, path) : nullptr;
    return (CueTable){made ? json_get(made, "owners") : json_list(), made ? json_get(made, "cues") : json_list()};
}

/* Adds an owner. quip is null for one that never says any. */
static void add_owner(CueTable *table, Json *owner, Json *missing, Json *quip)
{
    for (size_t i = 0; i < table->owners->count; i++) {
        NEED(!json_equal(json_get(table->owners->items[i], "owner"), owner), "two catalogs for %s", json_get_text(owner, "id"));
    }
    Json *entry = JSON_NEW({"owner", owner}, {"missing", missing});
    if (quip) {
        json_set(entry, QUIP, quip);
    }
    json_push(table->owners, entry);
}

/* Puts the table back into the pack with its earlier sources and the new ones. */
static void close_table(Pack *pack, const CueTable *table, const Json *sources)
{
    Json *document = JSON_NEW({"schema", json_text("motech.cues/1")}, {"pack", json_text(pack->id)}, {"owners", table->owners},
                              {"cues", table->rows});
    Json *all = pack_take(pack, table_path(pack));
    for (size_t i = 0; i < sources->count; i++) {
        json_push_once(all, sources->items[i]);
    }
    pack_add(pack, table_path(pack), json_write(document, false), all);
}

/* The cues of an owner that a converter fills in itself. */
static const char *const *cues_of(const char *kind, size_t *count)
{
    bool pickup = !strcmp(kind, "pickup");
    NEED(pickup || !strcmp(kind, "weapon"), "no converter writes the cues of a %s", kind);
    *count = pickup ? COUNT(PICKUP) : COUNT(WEAPON);
    return pickup ? PICKUP : WEAPON;
}

/* The sounds of the numbers that were asked for, since many pickups share one. */
typedef struct {
    struct {
        int64_t number;
        CueSounds sounds;
    } *items;
    size_t count, room;
} Found;

static CueSounds sounds_of(Found *found, Pack *pack, CueFinder find, int64_t number)
{
    for (size_t i = 0; i < found->count; i++) {
        if (found->items[i].number == number) {
            return found->items[i].sounds;
        }
    }
    CueSounds sounds = find(pack, number);
    PUSH(found, (typeof(*found->items)){number, sounds});
    return sounds;
}

static void fill_owner(Pack *pack, CueTable *table, const CueOwner *owner, CueFinder find, Found *found)
{
    const char *kind = json_get_text(owner->owner, "kind");
    size_t count, known = 0;
    const char *const *names = cues_of(kind, &count);
    Json *missing = json_list();
    add_owner(table, owner->owner, missing, nullptr);
    for (size_t n = 0; n < count; n++) {
        size_t before = table->rows->count;
        for (size_t i = 0; i < owner->wishes.count; i++) {
            const CueWish *wish = &owner->wishes.items[i];
            if (strcmp(wish->cue, names[n])) {
                continue;
            }
            known++;
            Json *cue = JSON_NEW({"cue", json_text(names[n])}, {"pick", json_text("random")}, {"gain", json_float(1)});
            CueSounds sounds = sounds_of(found, pack, find, wish->number);
            for (size_t k = 0; k < sounds.count; k++) {
                json_push(table->rows, cue_row(pack, cue, owner->owner, &sounds.items[k], wish->near));
            }
        }
        if (table->rows->count == before) {
            json_push(missing, json_text(names[n]));
        }
    }
    NEED(known == owner->wishes.count, "%s names a cue that no %s has", json_get_text(owner->owner, "id"), kind);
}

void cues_add(Pack *pack, const CueOwner *owners, size_t count, CueFinder find)
{
    CueTable table = open_table(pack);
    Json *sources = json_list();
    Found found = {0};
    for (size_t i = 0; i < count; i++) {
        fill_owner(pack, &table, &owners[i], find, &found);
        for (size_t k = 0; k < owners[i].sources->count; k++) {
            json_push_once(sources, owners[i].sources->items[k]);
        }
    }
    close_table(pack, &table, sources);
}

static bool is_owner(const Json *owner, const char *kind, const char *id)
{
    return !strcmp(json_get_text(owner, "kind"), kind) && (!id || !strcmp(json_get_text(owner, "id"), id));
}

void cues_answered(const Json *table, const char *kind, const char *id)
{
    const Json *owners = json_get(table, "owners"), *rows = json_get(table, "cues"), *entry = nullptr;
    for (size_t i = 0; i < owners->count; i++) {
        entry = is_owner(json_get(owners->items[i], "owner"), kind, id) ? owners->items[i] : entry;
    }
    NEED(entry, "the cue table does not name the %s %s", kind, id);
    size_t count, known = 0;
    const char *const *names = cues_of(kind, &count);
    for (size_t n = 0; n < count; n++) {
        size_t used = 0, left = times(json_get(entry, "missing"), nullptr, names[n]);
        for (size_t i = 0; i < rows->count; i++) {
            used += is_owner(json_get(rows->items[i], "owner"), kind, id) && !strcmp(json_get_text(rows->items[i], "cue"), names[n]);
        }
        NEED(used ? !left : left == 1, "the cue table does not name the cue %s of the %s %s once", names[n], kind, id);
        known += left;
    }
    NEED(known == json_get(entry, "missing")->count, "the %s %s misses a cue that no %s has", kind, id, kind);
}

size_t cues_owners(const Json *table, const char *kind)
{
    const Json *owners = json_get(table, "owners");
    size_t out = 0;
    for (size_t i = 0; i < owners->count; i++) {
        out += is_owner(json_get(owners->items[i], "owner"), kind, nullptr);
    }
    return out;
}

void cues_apply(Pack *pack, const Overlay *overlay, CueFinder find)
{
    NEED(!strcmp(overlay->to, table_path(pack)), "a cue catalog of %s goes to %s", pack->id, table_path(pack));
    const Json *catalog = json_read(overlay->data, overlay->file);
    check_catalog(catalog, pack);
    Json *owner = json_get(catalog, "owner");
    CueTable table = open_table(pack);
    add_owner(&table, owner, json_get(catalog, "missing"), json_find(catalog, QUIP));
    const char *id = json_get_text(owner, "id");
    const Json *cues = json_get(catalog, "cues");
    for (size_t i = 0; i < cues->count; i++) {
        const Json *cue = cues->items[i], *from = json_get(cue, "source");
        NEED(!strcmp(json_get_text(from, "bank"), "sfx"), "%s: a cue names the unknown bank %s", id, json_get_text(from, "bank"));
        int64_t number = json_get_int(from, "key");
        CueSounds sounds = find(pack, number);
        NEED(sounds.count, "%s: the sound number %lld plays nothing", id, (long long)number);
        for (size_t k = 0; k < sounds.count; k++) {
            json_push(table.rows, cue_row(pack, cue, owner, &sounds.items[k], false));
        }
    }
    Json *sources = json_list();
    json_push(sources, overlay->row);
    close_table(pack, &table, sources);
}
