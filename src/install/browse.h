/* The folder that the browser of the wizard shows. It looks the same on every system. */
#ifndef INSTALL_BROWSE_H
#define INSTALL_BROWSE_H

#include "install/line.h"

typedef enum { BROWSE_ROMS, BROWSE_FOLDERS } BrowseFor;

typedef struct {
    char name[256];
    bool folder, marked;
} Entry;

typedef struct {
    BrowseFor kind;
    char folder[PATH_ROOM]; /* empty for the list of the drives of Windows */
    Entry *items;           /* folders first, then the files that may hold a game */
    size_t count, room;
    char problem[256];
} Browser;

/* Shows a folder. One that cannot be read shows no entries and its problem. */
void browser_show(Browser *browser, const char *folder);
/* Opens a folder of the list, or marks a file. */
void browser_pick(Browser *browser, size_t index);
void browser_up(Browser *browser);
[[nodiscard]] size_t browser_marked(const Browser *browser);
/* The path of an entry. False when it is too long. */
[[nodiscard]] bool browser_path(const Browser *browser, size_t index, char out[static PATH_ROOM]);
void browser_free(Browser *browser);

#endif
