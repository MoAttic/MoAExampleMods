#include "install/wizard.h"

static int first_ready(const Wizard *wizard)
{
    for (size_t i = 0; i < wizard->place_count; i++) {
        if (wizard->places[i].ready) {
            return (int)i;
        }
    }
    return NO_PLACE;
}

void wizard_start(Wizard *wizard, const Machine *machine, const char *version)
{
    *wizard = (Wizard){.machine = machine, .version = version};
    wizard->place_count = places_find(machine, wizard->places);
    wizard->place = first_ready(wizard);
    (void)line_put(wizard->rom_folder, sizeof wizard->rom_folder, "%s", machine->home ? machine->home : "/");
}

void wizard_end(Wizard *wizard) { browser_free(&wizard->browser); }

Tally wizard_tally(const Wizard *wizard, bool installed)
{
    Tally out = {0};
    for (size_t i = 0; i < wizard->rom_count; i++) {
        const RomEntry *entry = &wizard->roms[i];
        if (entry->rom.converter && (!installed || entry->state == ENTRY_INSTALLED)) {
            out.roms++;
            out.characters += entry->rom.character_count;
        }
    }
    return out;
}

static bool all_read(const Wizard *wizard)
{
    for (size_t i = 0; i < wizard->rom_count; i++) {
        if (wizard->roms[i].state < ENTRY_READ) {
            return false;
        }
    }
    return true;
}

bool wizard_can_go_back(const Wizard *wizard) { return wizard->step != STEP_ROMS && wizard->phase == PHASE_READY; }

bool wizard_can_go_next(const Wizard *wizard)
{
    if (wizard->step == STEP_ROMS) {
        return all_read(wizard) && wizard_tally(wizard, false).roms;
    }
    if (wizard->step == STEP_PLACE) {
        return wizard->place != NO_PLACE && wizard->places[wizard->place].ready;
    }
    return wizard->phase != PHASE_RUNNING;
}

bool wizard_can_take(const Wizard *wizard)
{
    return wizard->browser.kind == BROWSE_ROMS ? browser_marked(&wizard->browser) > 0 : wizard->browser.folder[0] != 0;
}

/* The game may have started since the last look, and then its folder is there. */
static void look_again(Wizard *wizard)
{
    for (size_t i = 0; i < wizard->place_count; i++) {
        wizard->places[i].ready = wizard->machine->is_folder(wizard->places[i].folder);
    }
    if (wizard->place == NO_PLACE || !wizard->places[wizard->place].ready) {
        wizard->place = first_ready(wizard);
    }
}

static void show_step(Wizard *wizard, Step step)
{
    wizard->step = step;
    wizard->scroll = 0;
    wizard->notice[0] = 0;
    if (step == STEP_PLACE) {
        look_again(wizard);
    }
}

static void go_next(Wizard *wizard)
{
    if (!wizard_can_go_next(wizard)) {
        return;
    }
    if (wizard->step != STEP_INSTALL) {
        show_step(wizard, wizard->step + 1);
    } else if (wizard->phase == PHASE_READY) {
        wizard->phase = PHASE_RUNNING;
    } else {
        wizard->quit = true;
    }
}

static void add_rom(Wizard *wizard, const char *path)
{
    for (size_t i = 0; i < wizard->rom_count; i++) {
        if (!strcmp(wizard->roms[i].rom.path, path)) {
            (void)line_put(wizard->notice, sizeof wizard->notice, "%.200s is in the list already.", path_name(path));
            return;
        }
    }
    if (wizard->rom_count == WIZARD_ROMS) {
        (void)line_put(wizard->notice, sizeof wizard->notice, "The list is full. Remove a file first.");
        return;
    }
    RomEntry *entry = &wizard->roms[wizard->rom_count++];
    *entry = (RomEntry){.state = ENTRY_WAITING};
    (void)line_put(entry->rom.path, sizeof entry->rom.path, "%s", path);
}

static void remove_rom(Wizard *wizard, size_t index)
{
    wizard->rom_count--;
    memmove(&wizard->roms[index], &wizard->roms[index + 1], (wizard->rom_count - index) * sizeof *wizard->roms);
}

static void open_browser(Wizard *wizard, BrowseFor kind)
{
    wizard->browsing = true;
    wizard->browser.kind = kind;
    wizard->scroll = 0;
    wizard->notice[0] = 0;
    browser_show(&wizard->browser, kind == BROWSE_ROMS || !wizard->machine->home ? wizard->rom_folder : wizard->machine->home);
}

static void close_browser(Wizard *wizard)
{
    wizard->browsing = false;
    wizard->scroll = 0;
}

static void take_roms(Wizard *wizard)
{
    char path[PATH_ROOM];
    memcpy(wizard->rom_folder, wizard->browser.folder, sizeof wizard->rom_folder);
    close_browser(wizard);
    for (size_t i = 0; i < wizard->browser.count; i++) {
        if (wizard->browser.items[i].marked && browser_path(&wizard->browser, i, path)) {
            add_rom(wizard, path);
        }
    }
}

static void take_folder(Wizard *wizard)
{
    Destination place;
    Browser *browser = &wizard->browser;
    if (!place_of(wizard->machine, browser->folder, &place, browser->problem, sizeof browser->problem)) {
        return;
    }
    size_t at = 0;
    while (at < wizard->place_count && strcmp(wizard->places[at].folder, place.folder) != 0) {
        at++;
    }
    if (at == PLACES) {
        at--; /* the last one makes room */
    }
    wizard->places[at] = place;
    wizard->place_count += at == wizard->place_count;
    wizard->place = (int)at;
    close_browser(wizard);
}

static void act_in_browser(Wizard *wizard, Act act, size_t index)
{
    if (act == ACT_PICK_ENTRY && index < wizard->browser.count) {
        wizard->scroll = wizard->browser.items[index].folder ? 0 : wizard->scroll;
        browser_pick(&wizard->browser, index);
    } else if (act == ACT_UP) {
        wizard->scroll = 0;
        browser_up(&wizard->browser);
    } else if (act == ACT_CLOSE_BROWSER) {
        close_browser(wizard);
    } else if (act == ACT_TAKE && wizard_can_take(wizard)) {
        if (wizard->browser.kind == BROWSE_ROMS) {
            take_roms(wizard);
        } else {
            take_folder(wizard);
        }
    }
}

void wizard_act(Wizard *wizard, Act act, size_t index)
{
    if (wizard->browsing) {
        act_in_browser(wizard, act, index);
    } else if (act == ACT_CANCEL) {
        wizard_close(wizard);
    } else if (act == ACT_NEXT) {
        go_next(wizard);
    } else if (act == ACT_BACK && wizard_can_go_back(wizard)) {
        show_step(wizard, wizard->step - 1);
    } else if (act == ACT_ADD_ROMS && wizard->step == STEP_ROMS) {
        open_browser(wizard, BROWSE_ROMS);
    } else if (act == ACT_REMOVE_ROM && wizard->step == STEP_ROMS && !wizard->busy && index < wizard->rom_count) {
        wizard->notice[0] = 0;
        remove_rom(wizard, index);
    } else if (act == ACT_BROWSE_PLACE && wizard->step == STEP_PLACE) {
        open_browser(wizard, BROWSE_FOLDERS);
    } else if (act == ACT_PICK_PLACE && wizard->step == STEP_PLACE && index < wizard->place_count && wizard->places[index].ready) {
        wizard->place = (int)index;
    }
}

void wizard_confirm(Wizard *wizard) { wizard_act(wizard, wizard->browsing ? ACT_TAKE : ACT_NEXT, 0); }

void wizard_escape(Wizard *wizard) { wizard_act(wizard, wizard->browsing ? ACT_CLOSE_BROWSER : ACT_CANCEL, 0); }

void wizard_close(Wizard *wizard) { wizard->quit = wizard->phase != PHASE_RUNNING; }

bool wizard_next_job(Wizard *wizard, Job *out)
{
    if (wizard->busy) {
        return false;
    }
    bool running = wizard->phase == PHASE_RUNNING;
    for (size_t i = 0; i < wizard->rom_count; i++) {
        RomEntry *entry = &wizard->roms[i];
        bool installs = running && entry->rom.converter && entry->state == ENTRY_READ;
        if (entry->state != ENTRY_WAITING && !installs) {
            continue;
        }
        *out = (Job){.entry = i, .converter = entry->rom.converter};
        memcpy(out->source, entry->rom.path, sizeof out->source);
        if (installs) {
            memcpy(out->user, wizard->places[wizard->place].folder, sizeof out->user);
        }
        entry->state = installs ? ENTRY_INSTALLING : ENTRY_READING;
        wizard->busy = true;
        return true;
    }
    if (running) {
        wizard->phase = PHASE_DONE;
        wizard->scroll = 0;
    }
    return false;
}

/* One game gives one pack, so a second file of a game has nothing to add. */
static bool is_second(const Wizard *wizard, size_t index)
{
    for (size_t i = 0; i < wizard->rom_count; i++) {
        if (i != index && wizard->roms[i].rom.converter && wizard->roms[i].rom.converter == wizard->roms[index].rom.converter) {
            return true;
        }
    }
    return false;
}

void wizard_finish_job(Wizard *wizard, const Job *job)
{
    RomEntry *entry = &wizard->roms[job->entry];
    wizard->busy = false;
    if (job->converter) {
        entry->state = job->good ? ENTRY_INSTALLED : ENTRY_FAILED;
        memcpy(entry->message, job->message, sizeof entry->message);
        return;
    }
    entry->rom = job->rom;
    entry->state = ENTRY_READ;
    if (is_second(wizard, job->entry)) {
        (void)line_put(wizard->notice, sizeof wizard->notice, "%s is in the list already.", entry->rom.converter->title);
        remove_rom(wizard, job->entry);
    }
}
