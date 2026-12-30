/* The packs that this program makes. Each game has one folder, offers one converter and uses no other game. */
#ifndef GAMES_GAMES_H
#define GAMES_GAMES_H

#include "core/pack.h"
#include "core/pickup.h"
#include "core/weapon.h"

extern const Converter turok1_converter, turok2_converter, turok3_converter, gtasa_converter;

/* The name of a fighter of the first game in menu order, or NULL past the last one. */
[[nodiscard]] const char *turok1_character(size_t index);
/* The id of a fighter of the first game in menu order, or NULL past the last one. */
[[nodiscard]] const char *turok1_fighter_at(size_t index);
/* The fighters of the third source. */
enum { GTASA_FIGHTERS = 2 };
extern const char *const GTASA_FIGHTER_IDS[GTASA_FIGHTERS];
/* The row of a weapon of a game in menu order, or NULL past the last one. */
[[nodiscard]] const WeaponRow *turok1_weapon_at(size_t index);
[[nodiscard]] const WeaponRow *turok2_weapon_at(size_t index);
[[nodiscard]] const WeaponRow *turok3_weapon_at(size_t index);
/* The row of a pickup of a game, or NULL past the last one. */
[[nodiscard]] const PickupRow *turok1_pickup_at(size_t index);
[[nodiscard]] const PickupRow *turok2_pickup_at(size_t index);
[[nodiscard]] const PickupRow *turok3_pickup_at(size_t index);

#endif
