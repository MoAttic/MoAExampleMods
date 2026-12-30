/* Puts what this program makes into the user folder of the game. */
#ifndef INSTALL_INSTALL_H
#define INSTALL_INSTALL_H

#include "core/pack.h"

/* The games that this program takes characters from. */
[[nodiscard]] const Converter *const *converters(size_t *count);
/* The converter of a pack id, which has to be offered. */
[[nodiscard]] const Converter *converter_find(const char *id);
/* The ids of all packs in one line. */
[[nodiscard]] const char *converter_names(void);
/* The user folder of the game: the given one, or that of the one MonkeyWars on this machine. */
[[nodiscard]] const char *user_folder(const char *given);
/* Writes the archive to packs/<id>/<id>.<ending> in one step and answers the path. A folder that holds the pack with the other ending is
 * refused. Nothing else in the folder is touched. */
[[nodiscard]] const char *pack_install(const Converter *converter, Bytes archive, const char *user);
/* Makes the pack of a source and installs it. The message is its path, or the reason of a refusal, which ends nothing else. */
[[nodiscard]] bool pack_make(const Converter *converter, const char *source, const char *user, char *message, size_t room);

#endif
