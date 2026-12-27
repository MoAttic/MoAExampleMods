/* Puts what this program makes into the user folder of the game. */
#ifndef INSTALL_INSTALL_H
#define INSTALL_INSTALL_H

#include "core/pack.h"

/* The converter of a pack id, which has to be offered. */
[[nodiscard]] const Converter *converter_find(const char *id);
/* The ids of all packs in one line. */
[[nodiscard]] const char *converter_names(void);
/* The user folder of the game: the given one, or where Shimmy finds it for an install or beside a portable game. */
[[nodiscard]] const char *user_folder(const char *given);
/* Writes the archive to packs/<id>/<id>.<ending> in one step and answers the path. A folder that holds the pack with the other ending is
 * refused. Nothing else in the folder is touched. */
[[nodiscard]] const char *pack_install(const Converter *converter, Bytes archive, const char *user);
/* Bakes the light of every Rage Wars level from the pack that the game made of the cartridge, and lays it beside that pack in one step.
 * The game mounts every pack of that folder, so the light is there at its next start. Answers the path. tell gets one line for each level. */
[[nodiscard]] const char *light_install(const char *user, void (*tell)(const char *line));

#endif
