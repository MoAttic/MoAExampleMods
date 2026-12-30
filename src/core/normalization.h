/* The size, axes and light of each source game: catalogs/normalization.json (modinstaller.normalization/1). docs/Normalization.md is its
 * page. A fact that nobody read is null or unproven, and asking for it is refused. */
#ifndef CORE_NORMALIZATION_H
#define CORE_NORMALIZATION_H

#include "core/json.h"

/* The file that the installer holds, checked. */
[[nodiscard]] const Json *normalization(void);
void normalization_check(const Json *file);
/* The row of a game by its id, such as turok2. */
[[nodiscard]] const Json *normalization_game(const Json *file, const char *id);
/* Metres of a source unit at the true size of the game, from the collision radius of its player. */
[[nodiscard]] double normalization_unit(const Json *file, const char *id);
/* Metres of a source unit in a level of a pack, which is the true size times the gain of MonkeyWars. */
[[nodiscard]] double normalization_level_unit(const Json *file, const char *id);
/* Metres at the true size of the game for a stored splash radius. The game adds the collision radius of the target to it. */
[[nodiscard]] double normalization_splash_radius(const Json *file, const char *id, int stored);
/* The number that the game draws a figure, view_model, held or pickup with. */
[[nodiscard]] double normalization_draw_scale(const Json *file, const char *id, const char *model);

#endif
