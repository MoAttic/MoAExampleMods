/* The wizard without its window: choose the ROMs, choose the MonkeyWars that gets their characters, install.
 *
 * A window draws the wizard with view_build, hands it each click as an act and runs the jobs that it asks for. */
#ifndef INSTALL_WIZARD_H
#define INSTALL_WIZARD_H

#include "install/browse.h"
#include "install/places.h"
#include "install/work.h"

typedef enum { STEP_ROMS, STEP_PLACE, STEP_INSTALL, STEPS } Step;
typedef enum { PHASE_READY, PHASE_RUNNING, PHASE_DONE } Phase;
typedef enum { ENTRY_WAITING, ENTRY_READING, ENTRY_READ, ENTRY_INSTALLING, ENTRY_INSTALLED, ENTRY_FAILED } EntryState;

typedef struct {
    Rom rom;
    EntryState state;
    char message[WORK_MESSAGE]; /* why it failed */
} RomEntry;

typedef enum {
    ACT_NONE,
    ACT_BACK,
    ACT_NEXT,
    ACT_CANCEL,
    ACT_ADD_ROMS,
    ACT_REMOVE_ROM,   /* with its index */
    ACT_PICK_PLACE,   /* with its index */
    ACT_BROWSE_PLACE,
    ACT_PICK_ENTRY,   /* of the browser, with its index */
    ACT_UP,
    ACT_TAKE,         /* the marked files, or the folder that the browser shows */
    ACT_CLOSE_BROWSER,
} Act;

enum { WIZARD_ROMS = 16, NO_PLACE = -1 };

typedef struct {
    const Machine *machine;
    const char *version;
    Step step;
    Phase phase; /* of the last step */
    RomEntry roms[WIZARD_ROMS];
    size_t rom_count;
    Destination places[PLACES];
    size_t place_count;
    int place; /* the one that gets the packs, or NO_PLACE */
    bool browsing;
    Browser browser;
    char rom_folder[PATH_ROOM]; /* where the browser was last */
    char notice[256];
    int scroll; /* pixels of the list that shows, held in range by view_build */
    Act hovered;
    size_t hovered_index;
    bool busy; /* a job runs */
    bool quit;
} Wizard;

void wizard_start(Wizard *wizard, const Machine *machine, const char *version);
void wizard_end(Wizard *wizard);

void wizard_act(Wizard *wizard, Act act, size_t index);
/* What the Return key does, and what the Escape key and the close button of the window do. */
void wizard_confirm(Wizard *wizard);
void wizard_escape(Wizard *wizard);
void wizard_close(Wizard *wizard);

[[nodiscard]] bool wizard_can_go_back(const Wizard *wizard);
[[nodiscard]] bool wizard_can_go_next(const Wizard *wizard);
[[nodiscard]] bool wizard_can_take(const Wizard *wizard);

/* The next job, if one waits and none runs. The caller hands it back to wizard_finish_job once it is done. */
[[nodiscard]] bool wizard_next_job(Wizard *wizard, Job *out);
void wizard_finish_job(Wizard *wizard, const Job *job);

typedef struct {
    size_t roms, characters;
} Tally;
/* What the recognized ROMs hold, or what is installed of it. */
[[nodiscard]] Tally wizard_tally(const Wizard *wizard, bool installed);

#endif
