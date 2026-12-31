#include "core/ammo_pool.h"

static const char *const STORES[] = {"bullets", "energy", "explosives"};
/* The words that weapon.json keeps for itself beside the stores. */
static const char *const TAKEN[] = {"none", "power", "thrown", "melee"};

static const AmmoPool POOLS[] = {
    {"arrows", "Arrows", 50, 20, 20, "energy"},
    {"bio", "Bio", 75, 30, 30, "energy"},
    {"super", "Super", 3, 1, 1, nullptr},
    {"cerebral", "Cerebral", 5, 2, 2, nullptr},
    {"mines", "Mines", 3, 3, 3, nullptr},
    {"tek_arrows", "Tek Arrows", 10, 4, 4, nullptr},
    {"explosive_shells", "Explosive Shells", 20, 8, 8, "explosives"},
};

const AmmoPool *ammo_pool(const char *id)
{
    for (size_t i = 0; i < COUNT(POOLS); i++) {
        if (!strcmp(POOLS[i].id, id)) {
            return &POOLS[i];
        }
    }
    return nullptr;
}

bool ammo_store(const char *id) { return text_index(STORES, COUNT(STORES), id) >= 0; }

Json *ammo_pool_row(const AmmoPool *pool)
{
    Json *row = JSON_NEW({"id", json_text(pool->id)}, {"title", json_text(pool->title)}, {"max", json_int(pool->max)},
                         {"start", json_int(pool->start)}, {"pickup_amount", json_int(pool->pickup_amount)},
                         {"kind", json_text(pool->fallback ? "shared" : "power_pickup")});
    if (pool->fallback) {
        json_set(row, "fallback_pool", json_text(pool->fallback));
    }
    return row;
}

static size_t users(const char *id, const char *const *used, size_t count)
{
    size_t out = 0;
    for (size_t i = 0; i < count; i++) {
        out += !strcmp(used[i], id);
    }
    return out;
}

Json *ammo_pool_rows(const char *const *used, size_t count)
{
    Json *out = json_list();
    for (size_t i = 0; i < COUNT(POOLS); i++) {
        if (users(POOLS[i].id, used, count)) {
            json_push(out, ammo_pool_row(&POOLS[i]));
        }
    }
    return out;
}

void ammo_pools_check(const Json *pools, const char *const *used, size_t count)
{
    for (size_t i = 0; i < pools->count; i++) {
        const Json *pool = pools->items[i];
        const char *id = json_get_text(pool, "id");
        bool shared = !strcmp(json_get_text(pool, "kind"), "shared");
        size_t found = users(id, used, count);
        NEED(!ammo_store(id) && text_index(TAKEN, COUNT(TAKEN), id) < 0, "pack.json: the game keeps the word %s", id);
        NEED(shared == (json_find(pool, "fallback_pool") != nullptr), "pack.json: the fallback_pool of %s does not fit its kind", id);
        NEED(json_get_int(pool, "start") <= json_get_int(pool, "max") && json_get_int(pool, "pickup_amount") <= json_get_int(pool, "max"),
             "pack.json: %s brings more rounds than it holds", id);
        NEED(found >= (shared ? 2 : 1), "pack.json: %zu weapons use the pool %s, which are too few", found, id);
    }
}
