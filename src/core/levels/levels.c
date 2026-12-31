#include "core/levels/levels.h"

#include "core/level.h"
#include "core/level_view.h"
#include "core/normalization.h"
#include "core/number.h"
#include "core/schema.h"

/* The most bytes of a JSON document that the game parses, and of the files of a level that it reads. */
static const size_t DOCUMENT = 1u << 20, MODEL = 64u << 20, COLLISION = 32u << 20;
enum { TITLE = 32 };

LevelBank levels_bank(const Layout *layout, const Source *source, void *context)
{
    Span span = layout_span(layout, source, "levels");
    Spans bank = layout_bank(layout, source, "levels");
    const Json *facts = normalization();
    return (LevelBank){.count = bank.count, .context = context, .unit = normalization_unit(facts, layout->pack),
                       .radius = normalization_fact(facts, layout->pack, "body", "player_radius"),
                       .source = SOURCE_SPAN(source, span.start, span.end, {"slot", (int64_t)layout_slot(layout, "levels")})};
}

BytesList levels_parts(const Layout *layout, const Source *source, size_t archive)
{
    Spans bank = layout_bank(layout, source, "levels");
    Span span = span_at(&bank, archive, "level");
    return members(cut(source->data, span.start, span.end));
}

Vec levels_place(const LevelFrame *frame, Vec at)
{
    Vec out = vec_scaled(at, frame->metres);
    out.v[2] = frame->turned ? -out.v[2] : out.v[2];
    return out;
}

Json *levels_start(int64_t source, Vec at, double yaw)
{
    return JSON_NEW({"source", json_int(source)}, {"position", rounded_vec(at)}, {"yaw", json_float(rounded(yaw, 5) + 0.0)});
}

static Json *entry_of(int object, int actor, Vec at)
{
    return JSON_NEW({"object", json_int(object)}, {"actor", json_int(actor)}, {"position", rounded_vec(at)});
}

Json *levels_instance(int object, int actor, Vec at, Vec scale)
{
    Json *out = entry_of(object, actor, at);
    json_set(out, "scale",
             json_floats((double[]){rounded(scale.v[0], 5), rounded(scale.v[1], 5), rounded(scale.v[2], 5)}, 3));
    return out;
}

Json *levels_pickup(int object, int actor, Vec at, double radius)
{
    Json *out = entry_of(object, actor, at);
    json_set(out, "radius", json_float(rounded(radius, 4)));
    return out;
}

Json *levels_starts(const Warps *warps, size_t archive, const Ints *pads, const LevelFrame *frame)
{
    Json *out = json_list();
    for (size_t i = 0; i < warps->count; i++) {
        const Warp *warp = &warps->items[i];
        if (warp->level == archive && ints_index(pads, warp->key) < 0) {
            /* A turn of the z axis turns a yaw over as well. */
            json_push(out, levels_start(warp->key, levels_place(frame, warp->at), frame->turned ? -warp->yaw : warp->yaw));
        }
    }
    return out;
}

bool levels_leads_here(const Warps *warps, int key, size_t archive)
{
    for (size_t i = 0; i < warps->count; i++) {
        if (warps->items[i].key == key && warps->items[i].level == archive) {
            return true;
        }
    }
    return false;
}

int levels_most(const Ints *numbers)
{
    NEED(numbers->count, "a level has no region to take its light from");
    int out = numbers->items[0];
    size_t most = 0;
    for (size_t i = 0; i < numbers->count; i++) {
        size_t held = 0;
        for (size_t k = 0; k < numbers->count; k++) {
            held += numbers->items[k] == numbers->items[i];
        }
        if (held > most || (held == most && numbers->items[i] < out)) {
            most = held;
            out = numbers->items[i];
        }
    }
    return out;
}

/* The name of an archive in the letters that a title may hold, behind its number. */
static const char *title_of(size_t archive, const char *name)
{
    const char *given = name && *name ? name : "Archive";
    const char *mark = strrchr(given, '#'); /* a match names its file before the mark */
    given = mark && mark[1] ? mark + 1 : given;
    const char *out = text("%03zu %s", archive, given);
    char *letters = mem(TITLE + 1, 1);
    for (size_t i = 0; i < TITLE && out[i]; i++) {
        letters[i] = out[i] >= ' ' && out[i] <= '~' ? out[i] : '?';
    }
    return letters;
}

/* The authentic rig is that of the cartridge. The dynamic one is the same light with a shadow, for no one has authored another. */
static Json *lights_of(const LevelLight *light)
{
    Json *authentic = authentic_rig(light->ambient, light->colour, light->travel);
    Json *dynamic = authentic_rig(light->ambient, light->colour, light->travel);
    json_set(json_get(dynamic, "lights")->items[0], "shadow", json_bool(true));
    return JSON_NEW({"schema", json_text("motech.lights/1")}, {"authentic", authentic}, {"dynamic", dynamic});
}

/* The member lighting of level.json by the normalization contract: in metres, y up, right handed, colours 0 to 1. */
static Json *lighting_of(const ArchiveLevel *level)
{
    Json *rig = authentic_rig(level->light.ambient, level->light.colour, level->light.travel);
    json_set(rig, "form", json_text("level"));
    Json *fog = JSON_NEW({"form", json_text("region")}, {"fog", json_get(level->light.air, "fog")});
    Json *under = json_find(level->light.air, "underwater");
    if (under) {
        json_set(fog, "underwater", under);
    }
    return JSON_NEW({"normals", JSON_NEW({"form", json_text("vertex")})}, {"light_rig", rig}, {"fog", fog},
                    {"baked", JSON_NEW({"form", json_text(level->baked)})},
                    {"dynamic_hints", JSON_NEW({"form", json_text("absent")})});
}

static Bytes document_of(const Json *value, const char *name)
{
    Bytes out = json_write(value, true);
    NEED(out.size <= DOCUMENT, "%s has %zu bytes and the game reads %zu", name, out.size, DOCUMENT);
    schema_check_file(name, out);
    return out;
}

/* Writes the files of one archive and names its arena. Every file is checked before the first one goes in. */
static void add_level(Pack *pack, const LevelBank *bank, size_t number, Arenas *arenas, Json *row)
{
    json_set(row, "parts", json_int((int64_t)bank->parts(bank->context, number)));
    ArchiveLevel level = bank->read(bank->context, number);
    NEED(level.metres > 0, "level %zu states no unit", number);
    const char *id = text("a%03zu", number), *base = text("levels/%s/%s", pack->id, id);
    const char *path = text("%s/level.json", base), *model = text("%s/level.glb", base);
    const char *collision = text("%s/collision.bin", base);
    const char *lights = text("%s/lights.json", base), *atmosphere = text("%s/atmosphere.json", base);
    Json *document = JSON_NEW({"schema", json_text("motech.level/1")}, {"name", json_text(id)}, {"geometry", json_text(model)},
                              {"collision", json_text(collision)}, {"surfaces", level.surfaces}, {"starts", level.starts},
                              {"instances", level.instances}, {"pickups", level.pickups});
    if (level.nav) {
        json_set(document, "nav", level.nav);
    }
    json_set(document, "lighting", lighting_of(&level));
    json_set(level.light.air, "schema", json_text("motech.atmosphere/1"));
    Bytes written = document_of(document, path), rigs = document_of(lights_of(&level.light), lights);
    Bytes air = document_of(level.light.air, atmosphere);
    const char *moving = text("%s/mechanisms.json", base);
    Bytes mechanisms = level.mechanisms ? document_of(level.mechanisms, moving) : (Bytes){0};
    NEED(level.model.size <= MODEL, "level.glb has %zu bytes and the game reads %zu", level.model.size, MODEL);
    NEED(level.collision.size <= COLLISION, "collision.bin has %zu bytes and the game reads %zu", level.collision.size, COLLISION);
    pack_add(pack, model, level.model, level.sources);
    pack_add(pack, collision, level.collision, level.sources);
    pack_add(pack, lights, rigs, level.own);
    pack_add(pack, atmosphere, air, level.own);
    pack_add(pack, path, written, level.own);
    if (level.mechanisms) {
        pack_add(pack, moving, mechanisms, level.own);
    }
    const char *view = level.view.size ? level_view_path(pack->id, id) : nullptr;
    if (view) {
        pack_add(pack, view, level.view, level.own); /* the manifest has no room for the row of each model again */
    }
    const char *title = title_of(number, level.name);
    PUSH(arenas, (Arena){.id = id, .title = title, .level = path, .portrait = view});
    json_set(row, "title", json_text(title));
    json_set(row, "arena", json_text(id));
    json_set(row, "level_metres_per_unit", json_float(level.metres));
    json_set(row, "starts", json_int((int64_t)level.starts->count));
    if (level.notes.count) {
        json_set(row, "notes", json_texts(level.notes.items, level.notes.count));
    }
}

/* Whether the archive became an arena. A refusal of its reader ends it alone, and its row keeps the reason. */
static bool attempt(Pack *pack, const LevelBank *bank, size_t number, Arenas *arenas, Json *row)
{
    jmp_buf *outer = fail_trap, trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fail_trap = outer;
        json_set(row, "reason", json_text(text("%s", fail_message)));
        return false;
    }
    add_level(pack, bank, number, arenas, row);
    fail_trap = outer;
    return true;
}

void levels_export(Pack *pack, const LevelBank *bank, Arenas *arenas)
{
    Json *rows = json_list();
    int64_t made = 0;
    for (size_t i = 0; i < bank->count; i++) {
        Json *row = JSON_NEW({"archive", json_int((int64_t)i)});
        made += attempt(pack, bank, i, arenas, row);
        json_push(rows, row);
    }
    Json *report = JSON_NEW({"schema", json_text("modinstaller.levels/1")},
                            {"metres_per_unit", json_float(bank->unit)},
                            {"player_collision_radius", json_float(bank->radius)},
                            {"archives", json_int((int64_t)bank->count)}, {"arenas", json_int(made)},
                            {"refused", json_int((int64_t)bank->count - made)}, {"levels", rows});
    pack_add_from(pack, text("data/%s/levels.json", pack->id), json_write(report, false), bank->source);
}
