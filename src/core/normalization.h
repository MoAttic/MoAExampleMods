/* The size, light, sound, damage and bodies of each source game: catalogs/normalization.json (modinstaller.normalization/1).
 * docs/Normalization.md is its page. A fact that nobody read is null or unproven, and asking for a null number is refused. */
#ifndef CORE_NORMALIZATION_H
#define CORE_NORMALIZATION_H

#include "core/json.h"

/* The file that the installer holds, checked. */
[[nodiscard]] const Json *normalization(void);
void normalization_check(const Json *file);
/* The row of a game by its id, such as turok2. */
[[nodiscard]] const Json *normalization_game(const Json *file, const char *id);
/* A number that a game states in a group, such as pickup of draw_scale or sample_rate of sound. */
[[nodiscard]] double normalization_fact(const Json *file, const char *id, const char *group, const char *key);
/* Metres of a source unit at the true size of the game, where its hero stands from 1.7 to 1.9 m tall. */
[[nodiscard]] double normalization_unit(const Json *file, const char *id);
/* Metres of a source unit in a level of a pack, which is the true size times the gain of MonkeyWars. */
[[nodiscard]] double normalization_level_unit(const Json *file, const char *id);
/* The falloff that each effect of a game takes when its records name none. A game whose records do is refused. */
[[nodiscard]] const char *normalization_falloff(const Json *file, const char *id);
/* Metres of a level in a pack at which an effect with the falloff steep is silent. */
[[nodiscard]] double normalization_hearing_range(const Json *file, const char *id);
/* The loudness of a kind of cue, or peak, as a part of full scale. */
[[nodiscard]] double normalization_loudness(const Json *file, const char *kind);
/* Metres at the true size of the game for a stored splash radius. The game adds the collision radius of the target to it. */
[[nodiscard]] double normalization_splash_radius(const Json *file, const char *id, int stored);
/* Points of a MonkeyWars fighter that take the same share of its health as a hurt takes of the health of the hero. */
[[nodiscard]] double normalization_damage(const Json *file, const char *id, double hurt);

#endif
