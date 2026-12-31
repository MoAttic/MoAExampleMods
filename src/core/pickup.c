#include "core/pickup.h"

enum { PATH_MOST = 159 };

/* The names of the looks in the document. The owner of the cues of a look has the name behind the id of its pickup, but for the base one. */
static const char *const MODES[] = {"base", "singleplayer", "multiplayer"};
static const char *const ROLES[] = {"health", "armor", "ammo", "weapon"}; /* that the ids of the game start with */

static const char *document_path(const Pack *pack) { return text("data/%s/pickups.json", pack->id); }

static const char *voice(const char *id, const char *mode) { return !strcmp(mode, MODES[0]) ? id : text("%s.%s", id, mode); }

const char *pickup_model(Pack *pack, const LevelPictures *pictures, const WeaponMesh *mesh, size_t object, const Json *sources)
{
    const char *path = text("models/%s/pickup_%04zu.glb", pack->id, object);
    if (!pack_find(pack, path)) {
        pack_add(pack, path, weapon_model(mesh, pictures), json_copy(sources));
    }
    return path;
}

static Json *look_json(const PickupLook *look)
{
    /* no pickup of a Turok game rises, beats or throws a light */
    Json *motion = JSON_NEW({"spin", json_tidy(look->spin)}, {"bob_height", json_int(0)}, {"bob_seconds", json_int(0)},
                            {"scale", json_int(1)}, {"pulse", json_int(0)}, {"pulse_seconds", json_int(0)});
    Json *out = JSON_NEW({"model", json_text(look->model)}, {"animation", motion});
    if (look->icon) {
        json_set(out, "icon", json_text(look->icon));
    }
    return out;
}

static CueOwner look_owner(const char *id, const char *mode, const PickupLook *look, const Json *sources)
{
    CueOwner out = {.owner = JSON_NEW({"kind", json_text("pickup")}, {"id", json_text(voice(id, mode))}), .sources = sources};
    const struct {
        const char *cue;
        int number;
    } sounds[] = {{"pickup", look->taken}, {"respawn", look->back}};
    for (size_t i = 0; i < COUNT(sounds); i++) {
        if (sounds[i].number > 0) {
            PUSH(&out.wishes, (CueWish){.cue = sounds[i].cue, .number = sounds[i].number});
        }
    }
    return out;
}

void pickups_write(Pack *pack, const Pickups *pickups, CueFinder find, const Json *sources)
{
    Json *list = json_list();
    CueOwner *owners = mem(pickups->count * PICKUP_LOOKS, sizeof *owners);
    size_t count = 0;
    for (size_t i = 0; i < pickups->count; i++) {
        const Pickup *pickup = &pickups->items[i];
        const PickupLook *story = &pickup->looks[PICKUP_STORY], *match = &pickup->looks[PICKUP_MATCH];
        const PickupLook *base = story->model ? story : match;
        NEED(base->model, "the pickup %s has no look", pickup->id);
        Json *row = JSON_NEW({"id", json_text(pickup->id)}, {"role", json_text(pickup->role)}, {"base", look_json(base)});
        owners[count++] = look_owner(pickup->id, "base", base, sources);
        if (story->model && match->model) {
            json_set(row, "multiplayer", look_json(match));
            owners[count++] = look_owner(pickup->id, "multiplayer", match, sources);
        }
        json_push(list, row);
    }
    Json *document = JSON_NEW({"schema", json_text("monkeywars.pickup/1")}, {"pack", json_text(pack->id)}, {"pickups", list});
    pack_add(pack, document_path(pack), json_write(document, false), json_copy(sources));
    cues_add(pack, owners, count, find);
}

static void check_file(const Pack *pack, const Json *look, const char *key, const char *id)
{
    const Json *path = json_find(look, key);
    NEED(!path || (strlen(path->text) <= PATH_MOST && pack_find(pack, path->text)), "pickup %s names %s, which the pack does not hold", id,
         path->text);
}

static void check_look(const Pack *pack, const Json *look, const char *id)
{
    const Json *motion = json_get(look, "animation");
    check_file(pack, look, "model", id);
    check_file(pack, look, "icon", id);
    NEED(!json_get_number(motion, "bob_height") || json_get_number(motion, "bob_seconds") >= 0.1, "pickup %s rises in no time", id);
    NEED(!json_get_number(motion, "pulse") || json_get_number(motion, "pulse_seconds") >= 0.1, "pickup %s beats in no time", id);
}

/* The game gives a pickup its role. Every id of it starts with the role or stands for a power, a flag or a key. */
static void check_role(const char *id, const char *role)
{
    for (size_t i = 0; i < COUNT(ROLES); i++) {
        size_t size = strlen(ROLES[i]);
        bool named = !strncmp(id, ROLES[i], size) && id[size] == '_';
        NEED(named == !strcmp(role, ROLES[i]), "the pickup %s does not fit the role %s", id, role);
    }
}

void pickups_check(const Pack *pack)
{
    const char *path = document_path(pack);
    if (!pack_find(pack, path)) {
        return;
    }
    const Json *document = pack_json(pack, path), *list = json_get(document, "pickups");
    const Json *table = pack_json(pack, text("data/%s/cues.json", pack->id));
    size_t looks = 0;
    NEED(!strcmp(json_get_text(document, "pack"), pack->id), "%s names another pack", path);
    for (size_t i = 0; i < list->count; i++) {
        const Json *row = list->items[i];
        const char *id = json_get_text(row, "id");
        for (size_t k = 0; k < i; k++) {
            NEED(strcmp(json_get_text(list->items[k], "id"), id), "the pickup %s stands twice", id);
        }
        check_role(id, json_get_text(row, "role"));
        for (size_t mode = 0; mode < COUNT(MODES); mode++) {
            const Json *look = json_find(row, MODES[mode]);
            if (look) {
                check_look(pack, look, id);
                cues_answered(table, "pickup", voice(id, MODES[mode]));
                looks++;
            }
        }
    }
    size_t owners = cues_owners(table, "pickup");
    NEED(owners == looks, "the cue table answers for %zu looks of pickups, and the pack has %zu", owners, looks);
}
