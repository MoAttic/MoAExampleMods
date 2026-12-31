#include "core/schema.h"

#include "core/assets.h"

static const char *const KNOWN[] = {
    "type", "properties", "required", "additionalProperties", "items",   "minItems", "maxItems",
    "enum", "const",      "pattern",  "minimum",              "maximum", "$ref",     "maxBytes",
    "description", /* read by people only */
};

/* The JSON files of a pack: folder, pack id, then the file. It is named after its schema, but for a list, which names its schema here.
 * The game reads those of motech and monkeywars. */
static const struct {
    const char *path, *prefix, *name;
} PACK_FILES[] = {
    {"data/[a-z0-9_.-]+/(pack|cues)\\.json", "motech", nullptr},
    {"data/[a-z0-9_.-]+/pickups\\.json", "monkeywars", "pickup"},
    {"data/[a-z0-9_.-]+/(extract-manifest|levels|sounds|pictures|shapes|figures)\\.json", "modinstaller", nullptr},
    {"data/[a-z0-9_.-]+/[a-z0-9_.-]+/(rig|ragdoll|clips|skins)\\.json", "motech", nullptr},
    {"data/[a-z0-9_.-]+/[a-z0-9_.-]+/preview_clips\\.json", "motech", "clips"},
    {"data/[a-z0-9_.-]+/[a-z0-9_.-]+/(gibs|weapon)\\.json", "monkeywars", nullptr},
    {"data/[a-z0-9_.-]+/[a-z0-9_.-]+/select_exit\\.json", "motech", "select-exit"},
    {"levels/[a-z0-9_.-]+/[a-z0-9_.-]+/mechanisms\\.json", "modinstaller", nullptr},
    {"levels/[a-z0-9_.-]+/[a-z0-9_.-]+/(level|spawns|waypoints|lights|light-profile|baked-light|atmosphere|camera-tour)\\.json", "motech",
     nullptr},
};

const Json *schema_load(const char *schema)
{
    const char *slash = strchr(schema, '/');
    NEED(slash, "the schema %s has no version", schema);
    return asset_json(text("schemas/%.*s.%s.schema.json", (int)(slash - schema), schema, slash + 1));
}

static bool has_kind(const Json *value, const char *kind)
{
    static const struct {
        const char *name;
        JsonKind kind;
    } kinds[] = {{"object", JSON_OBJECT}, {"array", JSON_LIST},  {"string", JSON_TEXT},
                 {"integer", JSON_INT},   {"number", JSON_FLOAT}, {"boolean", JSON_BOOL}};
    for (size_t i = 0; i < COUNT(kinds); i++) {
        if (!strcmp(kind, kinds[i].name)) {
            return value->kind == kinds[i].kind || (kinds[i].kind == JSON_FLOAT && value->kind == JSON_INT);
        }
    }
    fail("the type %s is not known", kind);
}

static double limit(const Json *schema, const char *key, double other)
{
    const Json *found = json_find(schema, key);
    return found ? json_number(found) : other;
}

static void check_list(const Json *value, const Json *schema, const char *at)
{
    double count = (double)value->count;
    NEED(limit(schema, "minItems", 0) <= count && count <= limit(schema, "maxItems", count),
         "%s: %zu entries are too few or too many", at, value->count);
    const Json *items = json_get(schema, "items");
    for (size_t i = 0; i < value->count; i++) {
        schema_check(value->items[i], items, text("%s[%zu]", at, i));
    }
}

static void check_object(const Json *value, const Json *schema, const char *at)
{
    const Json *named = json_find(schema, "properties"), *other = json_get(schema, "additionalProperties");
    const Json *required = json_find(schema, "required");
    for (size_t i = 0; required && i < required->count; i++) {
        NEED(json_find(value, required->items[i]->text), "%s: %s is missing", at, required->items[i]->text);
    }
    for (size_t i = 0; i < value->count; i++) {
        const char *key = value->keys[i];
        const Json *rule = named ? json_find(named, key) : nullptr;
        NEED(rule || other->kind == JSON_OBJECT, "%s: %s is not a known field", at, key);
        schema_check(value->items[i], rule ? rule : other, text("%s.%s", at, key));
    }
}

void schema_check(const Json *value, const Json *schema, const char *at)
{
    for (size_t i = 0; i < schema->count; i++) {
        NEED(text_index(KNOWN, COUNT(KNOWN), schema->keys[i]) >= 0, "%s: the schema uses %s, which this checker does not know",
             at, schema->keys[i]);
    }
    const Json *rule = json_find(schema, "$ref");
    if (rule) {
        schema_check(value, json_get(asset_json("schemas/defs.json"), rule->text), at);
    }
    const Json *kind = json_find(schema, "type");
    NEED(!kind || has_kind(value, kind->text), "%s: the value is no %s", at, kind->text);
    rule = json_find(schema, "const");
    NEED(!rule || json_equal(value, rule), "%s: the value is not allowed", at);
    rule = json_find(schema, "enum");
    bool listed = !rule;
    for (size_t i = 0; rule && i < rule->count; i++) {
        listed = listed || json_equal(value, rule->items[i]);
    }
    NEED(listed, "%s: %s is not allowed", at, value->kind == JSON_TEXT ? value->text : "the value");
    rule = json_find(schema, "pattern");
    NEED(!rule || pattern_fits(rule->text, value->text), "%s: %.60s does not have the form %s", at, value->text, rule->text);
    rule = json_find(schema, "maxBytes");
    NEED(!rule || strlen(value->text) <= (size_t)json_number(rule), "%s: %.60s has more than %g bytes", at, value->text,
         json_number(rule));
    if (kind && json_is_number(value)) {
        double number = json_number(value);
        NEED(limit(schema, "minimum", number) <= number && number <= limit(schema, "maximum", number), "%s: %g is out of range",
             at, number);
    }
    if (kind && value->kind == JSON_LIST) {
        check_list(value, schema, at);
    }
    if (kind && value->kind == JSON_OBJECT) {
        check_object(value, schema, at);
    }
}

void schema_check_file(const char *path, Bytes data)
{
    size_t kind = 0;
    while (kind < COUNT(PACK_FILES) && !pattern_fits(PACK_FILES[kind].path, path)) {
        kind++;
    }
    NEED(kind < COUNT(PACK_FILES), "%s: no schema covers this file", path);
    const char *file = strrchr(path, '/') + 1, *name = PACK_FILES[kind].name;
    name = name ? name : text("%.*s", (int)(strlen(file) - strlen(".json")), file);
    schema_check(json_read(data, path), schema_load(text("%s.%s/1", PACK_FILES[kind].prefix, name)), path);
}
