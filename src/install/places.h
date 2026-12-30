/* Finds the user folder of MonkeyWars, where the game reads its packs.
 *
 * A portable game has portable.txt beside its program and keeps its files in user/ there. An installed one keeps them in the data folder
 * of the user: $XDG_DATA_HOME/monkeywars or ~/.local/share/monkeywars on Linux, %APPDATA%\monkeywars on Windows. */
#ifndef INSTALL_PLACES_H
#define INSTALL_PLACES_H

#include "install/line.h"

typedef enum { PLACE_INSTALLED, PLACE_PORTABLE, PLACE_CHOSEN } PlaceMode;

typedef struct {
    PlaceMode mode;
    bool ready; /* the folder is there. The game makes it as it starts for the first time */
    char folder[PATH_ROOM];
} Destination;

/* What the search asks of a machine. A text that the machine lacks is NULL. */
typedef struct {
    bool windows;
    const char *beside; /* the folder of this program */
    const char *home;
    const char *data_home;        /* Linux: XDG_DATA_HOME */
    const char *app_data;         /* Windows: the roaming data of the user */
    const char *local_app_data;   /* Windows */
    const char *program_files[2]; /* Windows: of 64 bit and of 32 bit programs */
    const char *registered[2];    /* Windows: InstallLocation of the uninstall entry, of the machine and of the user */
    bool (*is_file)(const char *path);
    bool (*is_folder)(const char *path);
} Machine;

/* This machine. */
[[nodiscard]] const Machine *machine_here(void);

enum { PLACES = 12 };
/* Every MonkeyWars on the machine, the portable ones first. */
[[nodiscard]] size_t places_find(const Machine *machine, Destination out[static PLACES]);
/* The place that a folder of the user means: that of a game, or a user folder. False with the reason for any other folder. */
[[nodiscard]] bool place_of(const Machine *machine, const char *folder, Destination *out, char *reason, size_t room);

#endif
