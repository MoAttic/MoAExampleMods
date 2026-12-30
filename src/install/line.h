/* Text in fixed memory, for the thread of the window. The memory of core/common.h belongs to the thread that makes a pack. */
#ifndef INSTALL_LINE_H
#define INSTALL_LINE_H

#include "core/common.h"

enum { PATH_ROOM = 1024 };

/* Writes a text as printf does. One that does not fit is cut, and the answer is false. */
[[gnu::format(PRINTF_FORM, 3, 4)]] bool line_put(char *out, size_t room, const char *format, ...);
/* The part of a path behind its last separator. */
[[nodiscard]] const char *path_name(const char *path);
/* Puts a name behind a folder. False when the path is too long. */
[[nodiscard]] bool path_join(char out[static PATH_ROOM], const char *folder, const char *name, char separator);
/* The folder that holds a path. False for the top of the machine or of a drive. */
[[nodiscard]] bool path_parent(char out[static PATH_ROOM], const char *path);

#endif
