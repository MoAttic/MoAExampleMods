/* The ammunition pools that weapons share, beside the three stores of the game. A pool has the same values in every pack, since the
 * weapons of all packs that name it draw on one store of rounds. */
#ifndef CORE_AMMO_POOL_H
#define CORE_AMMO_POOL_H

#include "core/json.h"

typedef struct {
    const char *id, *title;
    int max, start, pickup_amount;
    const char *fallback; /* the store of the game whose ammunition fills a shared pool, NULL for a pool of power weapons */
} AmmoPool;

/* The pool with an id, or NULL. */
[[nodiscard]] const AmmoPool *ammo_pool(const char *id);
/* Whether a word names a store of the game: bullets, energy or explosives. */
[[nodiscard]] bool ammo_store(const char *id);
/* The entry of a pool in the listing of a pack. */
[[nodiscard]] Json *ammo_pool_row(const AmmoPool *pool);
/* The entries of the pools that weapons name, each once and in the order of the table. */
[[nodiscard]] Json *ammo_pool_rows(const char *const *used, size_t count);
/* Checks the pools of a listing: every shared one has two weapons at least and every other one has one. used holds the pool of each
 * weapon. */
void ammo_pools_check(const Json *pools, const char *const *used, size_t count);

#endif
