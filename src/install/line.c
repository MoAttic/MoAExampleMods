#include "install/line.h"

#include <stdarg.h>
#include <stdio.h>

bool line_put(char *out, size_t room, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(out, room, format, arguments);
    va_end(arguments);
    return length >= 0 && (size_t)length < room;
}

static bool separates(char letter) { return letter == '/' || letter == '\\'; }

const char *path_name(const char *path)
{
    const char *out = path;
    for (const char *at = path; *at; at++) {
        out = separates(*at) && at[1] ? at + 1 : out;
    }
    return out;
}

/* The length of a path without the separators at its end. The one of a root stays. */
static size_t bare(const char *path)
{
    size_t size = strlen(path);
    while (size > 1 && separates(path[size - 1]) && path[size - 2] != ':') {
        size--;
    }
    return size;
}

bool path_join(char out[static PATH_ROOM], const char *folder, const char *name, char separator)
{
    size_t size = bare(folder);
    if (size && separates(folder[size - 1])) {
        return line_put(out, PATH_ROOM, "%.*s%s", (int)size, folder, name);
    }
    return line_put(out, PATH_ROOM, "%.*s%c%s", (int)size, folder, separator, name);
}

bool path_parent(char out[static PATH_ROOM], const char *path)
{
    size_t size = bare(path);
    while (size && !separates(path[size - 1])) {
        size--;
    }
    if (!size || size == bare(path)) {
        return false;
    }
    if (!line_put(out, PATH_ROOM, "%.*s", (int)size, path)) {
        return false;
    }
    out[bare(out)] = 0;
    return true;
}
