#include "install/browse.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <windows.h>
static const char SEPARATOR = '\\';
#else
static const char SEPARATOR = '/';
#endif

static bool may_hold_a_game(const char *name)
{
    static const char *const endings[] = {".z64", ".n64", ".v64", ".zip", ".chd"};
    size_t size = strlen(name);
    for (size_t i = 0; i < COUNT(endings); i++) {
        if (size > 4 && !strcasecmp(name + size - 4, endings[i])) {
            return true;
        }
    }
    return false;
}

static int by_kind_and_name(const void *a, const void *b)
{
    const Entry *x = a, *y = b;
    if (x->folder != y->folder) {
        return x->folder ? -1 : 1;
    }
    int order = strcasecmp(x->name, y->name);
    return order ? order : strcmp(x->name, y->name);
}

static bool add(Browser *browser, const char *name, bool folder)
{
    if (browser->count == browser->room) {
        size_t room = browser->room ? 2 * browser->room : 64;
        Entry *items = realloc(browser->items, room * sizeof *items);
        if (!items) {
            (void)line_put(browser->problem, sizeof browser->problem, "There is no memory for the whole folder.");
            return false;
        }
        browser->items = items;
        browser->room = room;
    }
    Entry entry = {.folder = folder};
    if (line_put(entry.name, sizeof entry.name, "%s", name)) {
        browser->items[browser->count++] = entry;
    }
    return true;
}

#ifdef _WIN32
static void list_drives(Browser *browser)
{
    DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; i++) {
        if (drives >> i & 1) {
            (void)add(browser, (char[]){(char)('A' + i), ':', '\\', 0}, true);
        }
    }
}
#endif

static bool is_folder(const char *path)
{
    struct stat found;
    return !stat(path, &found) && S_ISDIR(found.st_mode);
}

/* A hidden folder shows only where a folder is wanted, for the user folder of a game may stand in one. */
static bool wanted(const Browser *browser, const char *name, bool folder)
{
    if (!strcmp(name, ".") || !strcmp(name, "..")) {
        return false;
    }
    return folder ? browser->kind == BROWSE_FOLDERS || name[0] != '.' : browser->kind == BROWSE_ROMS && may_hold_a_game(name);
}

static void list_folder(Browser *browser)
{
    DIR *folder = opendir(browser->folder);
    if (!folder) {
        (void)line_put(browser->problem, sizeof browser->problem, "This folder cannot be read: %s.", strerror(errno));
        return;
    }
    for (const struct dirent *found; (found = readdir(folder));) {
        char path[PATH_ROOM];
        bool fits = path_join(path, browser->folder, found->d_name, SEPARATOR), inner = fits && is_folder(path);
        if (fits && wanted(browser, found->d_name, inner) && !add(browser, found->d_name, inner)) {
            break;
        }
    }
    (void)closedir(folder);
}

void browser_show(Browser *browser, const char *folder)
{
    char path[PATH_ROOM];
    (void)line_put(path, sizeof path, "%s", folder); /* the caller may name the folder of the browser itself */
    memcpy(browser->folder, path, sizeof path);
    browser->count = 0;
    browser->problem[0] = 0;
#ifdef _WIN32
    if (!path[0]) {
        list_drives(browser);
        return;
    }
#endif
    list_folder(browser);
    if (browser->count) {
        qsort(browser->items, browser->count, sizeof *browser->items, by_kind_and_name);
    }
}

bool browser_path(const Browser *browser, size_t index, char out[static PATH_ROOM])
{
    const char *name = browser->items[index].name;
    return browser->folder[0] ? path_join(out, browser->folder, name, SEPARATOR) : line_put(out, PATH_ROOM, "%s", name);
}

void browser_pick(Browser *browser, size_t index)
{
    char path[PATH_ROOM];
    if (index >= browser->count) {
        return;
    }
    if (!browser->items[index].folder) {
        browser->items[index].marked = !browser->items[index].marked;
    } else if (browser_path(browser, index, path)) {
        browser_show(browser, path);
    }
}

void browser_up(Browser *browser)
{
    char path[PATH_ROOM];
    if (path_parent(path, browser->folder)) {
        browser_show(browser, path);
#ifdef _WIN32
    } else {
        browser_show(browser, "");
#endif
    }
}

size_t browser_marked(const Browser *browser)
{
    size_t out = 0;
    for (size_t i = 0; i < browser->count; i++) {
        out += browser->items[i].marked;
    }
    return out;
}

void browser_free(Browser *browser)
{
    free(browser->items);
    *browser = (Browser){0};
}
