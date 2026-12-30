#include "install/places.h"

#include <stdlib.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>
#endif

#include "shimmy/paths.h"

static const char GAME[] = "monkeywars", MARKER[] = "portable.txt", USER[] = "user";

static bool join(const Machine *machine, char out[static PATH_ROOM], const char *folder, const char *name)
{
    return folder && *folder && path_join(out, folder, name, machine->windows ? '\\' : '/');
}

static bool holds_file(const Machine *machine, const char *folder, const char *name)
{
    char path[PATH_ROOM];
    return join(machine, path, folder, name) && machine->is_file(path);
}

/* The program is called monkeywars.bin beside the start script of the Linux archive. */
static bool holds_game(const Machine *machine, const char *folder)
{
    static const char *const names[] = {"monkeywars", "monkeywars.exe", "monkeywars.bin"};
    for (size_t i = 0; i < COUNT(names); i++) {
        if (holds_file(machine, folder, names[i])) {
            return true;
        }
    }
    return false;
}

static bool is_portable(const Machine *machine, const char *folder)
{
    return holds_game(machine, folder) && holds_file(machine, folder, MARKER);
}

/* The user folder of an installed game. */
static bool standard_folder(const Machine *machine, char out[static PATH_ROOM])
{
    if (machine->windows) {
        return join(machine, out, machine->app_data, GAME);
    }
    if (machine->data_home && machine->data_home[0] == '/') {
        return join(machine, out, machine->data_home, GAME);
    }
    char share[PATH_ROOM];
    return join(machine, share, machine->home, ".local/share") && join(machine, out, share, GAME);
}

/* The folders where the setup of the game, its packages or the user put the program. */
static size_t program_folders(const Machine *machine, char out[static PLACES][PATH_ROOM])
{
    size_t count = 0;
    if (machine->beside) {
        count += line_put(out[count], PATH_ROOM, "%s", machine->beside);
        count += path_parent(out[count], machine->beside);
    }
    if (!machine->windows) {
        count += standard_folder(machine, out[count]);
        count += line_put(out[count], PATH_ROOM, "/usr/lib/games/monkeywars");
        return count;
    }
    for (size_t i = 0; i < COUNT(machine->registered); i++) {
        count += machine->registered[i] && line_put(out[count], PATH_ROOM, "%s", machine->registered[i]);
    }
    for (size_t i = 0; i < COUNT(machine->program_files); i++) {
        count += join(machine, out[count], machine->program_files[i], "MonkeyWars");
    }
    count += join(machine, out[count], machine->local_app_data, "MonkeyWars");
    return count;
}

static bool portable_place(const Machine *machine, const char *program, Destination *out)
{
    *out = (Destination){.mode = PLACE_PORTABLE};
    if (!is_portable(machine, program) || !join(machine, out->folder, program, USER)) {
        return false;
    }
    out->ready = machine->is_folder(out->folder);
    return true;
}

static bool installed_place(const Machine *machine, Destination *out)
{
    *out = (Destination){.mode = PLACE_INSTALLED};
    if (!standard_folder(machine, out->folder)) {
        return false;
    }
    out->ready = machine->is_folder(out->folder);
    return true;
}

size_t places_find(const Machine *machine, Destination out[static PLACES])
{
    char programs[PLACES][PATH_ROOM];
    size_t count = 0, known = program_folders(machine, programs);
    bool installed = false;
    for (size_t i = 0; i < known; i++) {
        Destination found;
        if (!portable_place(machine, programs[i], &found)) {
            installed = installed || holds_game(machine, programs[i]);
            continue;
        }
        bool listed = false;
        for (size_t k = 0; k < count; k++) {
            listed = listed || !strcmp(out[k].folder, found.folder);
        }
        if (!listed) {
            out[count++] = found;
        }
    }
    /* On Linux the program of a portable game may stand where an installed one keeps its files. That folder is then no user folder. */
    Destination standard;
    if (installed_place(machine, &standard) && !is_portable(machine, standard.folder) && (installed || standard.ready)) {
        out[count++] = standard;
    }
    return count;
}

static bool is_user_of_portable(const Machine *machine, const char *folder, Destination *out)
{
    char program[PATH_ROOM];
    return !strcmp(path_name(folder), USER) && path_parent(program, folder) && portable_place(machine, program, out);
}

bool place_of(const Machine *machine, const char *folder, Destination *out, char *reason, size_t room)
{
    char packs[PATH_ROOM];
    Destination standard;
    bool known = installed_place(machine, &standard);
    if (portable_place(machine, folder, out) || is_user_of_portable(machine, folder, out)) {
        /* a portable game */
    } else if (known && (holds_game(machine, folder) || (standard.ready && !strcmp(standard.folder, folder)))) {
        *out = standard;
    } else if (join(machine, packs, folder, "packs") && machine->is_folder(packs)) {
        *out = (Destination){.mode = PLACE_CHOSEN, .ready = true};
        (void)line_put(out->folder, sizeof out->folder, "%s", folder);
    } else {
        (void)line_put(reason, room, "This folder holds no MonkeyWars. Choose the folder of the game or its user folder.");
        return false;
    }
    if (!out->ready) {
        (void)line_put(reason, room, "This MonkeyWars has no user folder yet. Start the game once.");
    }
    return out->ready;
}

static bool is_file(const char *path)
{
    struct stat found;
    return !stat(path, &found) && S_ISREG(found.st_mode);
}

static bool is_folder(const char *path)
{
    struct stat found;
    return !stat(path, &found) && S_ISDIR(found.st_mode);
}

#ifdef _WIN32
static const char *known_folder(const KNOWNFOLDERID *id, char out[static PATH_ROOM])
{
    wchar_t *wide = nullptr;
    bool found = SHGetKnownFolderPath(id, 0, nullptr, &wide) == S_OK &&
                 WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, PATH_ROOM, nullptr, nullptr) > 0;
    CoTaskMemFree(wide);
    return found ? out : nullptr;
}

static const char *registered(HKEY root, char out[static PATH_ROOM])
{
    static const wchar_t key[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\MonkeyWars";
    wchar_t wide[PATH_ROOM];
    DWORD size = sizeof wide;
    bool found = RegGetValueW(root, key, L"InstallLocation", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, wide, &size) == ERROR_SUCCESS &&
                 WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, PATH_ROOM, nullptr, nullptr) > 1;
    return found ? out : nullptr;
}
#endif

const Machine *machine_here(void)
{
    static char beside[PATH_ROOM];
    static Machine out;
    out = (Machine){.is_file = is_file, .is_folder = is_folder, .beside = shimmy_paths_binary_dir(beside, sizeof beside) ? beside : nullptr};
#ifdef _WIN32
    static char paths[7][PATH_ROOM];
    out.windows = true;
    out.home = known_folder(&FOLDERID_Profile, paths[0]);
    out.app_data = known_folder(&FOLDERID_RoamingAppData, paths[1]);
    out.local_app_data = known_folder(&FOLDERID_LocalAppData, paths[2]);
    out.program_files[0] = known_folder(&FOLDERID_ProgramFiles, paths[3]);
    out.program_files[1] = known_folder(&FOLDERID_ProgramFilesX86, paths[4]);
    out.registered[0] = registered(HKEY_LOCAL_MACHINE, paths[5]);
    out.registered[1] = registered(HKEY_CURRENT_USER, paths[6]);
#else
    out.home = getenv("HOME");
    out.data_home = getenv("XDG_DATA_HOME");
#endif
    return &out;
}
