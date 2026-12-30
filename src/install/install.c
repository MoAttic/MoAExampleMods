#include "install/install.h"

#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>

#include "games/games.h"
#include "install/places.h"

/* Behind our own headers, for Windows defines the word near, which a cue has as a member. */
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

static const Converter *const CONVERTERS[] = {&turok1_converter, &turok2_converter, &turok3_converter, &gtasa_converter};

const Converter *const *converters(size_t *count)
{
    *count = COUNT(CONVERTERS);
    return CONVERTERS;
}

const Converter *converter_find(const char *id)
{
    for (size_t i = 0; i < COUNT(CONVERTERS); i++) {
        if (!strcmp(CONVERTERS[i]->id, id)) {
            return CONVERTERS[i];
        }
    }
    fail("no game offers the pack %s, only %s", id, converter_names());
}

const char *converter_names(void)
{
    const char *out = CONVERTERS[0]->id;
    for (size_t i = 1; i < COUNT(CONVERTERS); i++) {
        out = text("%s, %s", out, CONVERTERS[i]->id);
    }
    return out;
}

const char *user_folder(const char *given)
{
    if (given) {
        return given;
    }
    Destination places[PLACES];
    size_t count = places_find(machine_here(), places);
    const char *found = "", *out = nullptr;
    for (size_t i = 0; i < count; i++) {
        if (places[i].ready) {
            NEED(!out, "there is more than one MonkeyWars. Name the user folder of one with --user: %s, %s", found, places[i].folder);
            found = out = text("%s", places[i].folder);
        }
    }
    NEED(out, "no MonkeyWars was found that has run. Start the game once, or name its user folder with --user");
    return out;
}

static bool is_folder(const char *path)
{
    struct stat found;
    return !stat(path, &found) && S_ISDIR(found.st_mode);
}

static void make_folder(const char *path)
{
#ifdef _WIN32
    int made = _mkdir(path);
#else
    int made = mkdir(path, 0777);
#endif
    NEED(!made || (errno == EEXIST && is_folder(path)), "%s cannot be made: %s", path, strerror(errno));
}

static bool replace(const char *from, const char *to)
{
#ifdef _WIN32
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return !rename(from, to);
#endif
}

/* Writes a file in one step, so the game never finds a part of it. */
static const char *lay(const char *target, Bytes archive)
{
    const char *fresh = text("%s.new", target);
    FILE *file = fopen(fresh, "wb");
    NEED(file, "%s cannot be written: %s", fresh, strerror(errno));
    bool whole = fwrite(archive.data, 1, archive.size, file) == archive.size;
    whole = !fclose(file) && whole;
    if (!whole || !replace(fresh, target)) {
        (void)remove(fresh);
        fail("%s cannot be written", target);
    }
    return target;
}

const char *pack_install(const Converter *converter, Bytes archive, const char *user)
{
    NEED(is_folder(user), "%s is no folder. Start the game once so that it makes its own", user);
    const char *packs = text("%s/packs", user), *folder = text("%s/%s", packs, converter->id);
    make_folder(packs);
    make_folder(folder);
    /* The game refuses a folder that holds both kinds of pack. */
    const char *kind = !strcmp(converter->ending, "rompack") ? "modpak" : "rompack";
    const char *other = text("%s/%s.%s", folder, converter->id, kind);
    struct stat found;
    NEED(stat(other, &found) && errno == ENOENT, "%s is in the way of the new %s. Remove it and install again", other, converter->ending);
    return lay(text("%s/%s.%s", folder, converter->id, converter->ending), archive);
}

bool pack_make(const Converter *converter, const char *source, const char *user, char *message, size_t room)
{
    jmp_buf *const outer = fail_trap;
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fail_trap = outer;
        (void)line_put(message, room, "%s", fail_message);
        return false;
    }
    (void)line_put(message, room, "%s", pack_install(converter, pack_build(converter, source), user));
    fail_trap = outer;
    return true;
}
