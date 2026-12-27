#include "install/install.h"

#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#endif

#include "games/games.h"
#include "games/ragewars/ragewars.h"
#include "shimmy/paths.h"

static const Converter *const CONVERTERS[] = {&turok1_converter, &turok2_converter, &turok3_converter, &gtasa_converter};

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
    static const ShimmyGameDescriptor game = {.id = "monkeywars", .title = "MonkeyWars", .executable_name = "monkeywars"};
    static ShimmyPaths paths;
    char error[256];
    NEED(shimmy_paths_resolve_user(&game, given, &paths, error, sizeof error), "the user folder of the game is not known: %s",
         error);
    return paths.user_dir;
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

const char *light_install(const char *user, void (*tell)(const char *line))
{
    const char *folder = text("%s/games/ragewars", user);
    NEED(is_folder(folder), "%s is no folder. Start the game once so that it reads your cartridge", folder);
    return lay(text("%s/ragewars-light.pk3", folder), ragewars_light(read_file(text("%s/us-rev1.pk3", folder)), tell));
}
