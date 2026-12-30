/* The steps of the wizard and what its window shows, with a made machine and made jobs. */
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "games/games.h"
#include "install/view.h"
#include "install/wizard.h"
#include "test.h"

static const char USER_FOLDER[] = "/home/ann/.local/share/monkeywars";

static bool no_file(const char *path) { return !path; }
static bool only_user_folder(const char *path) { return !strcmp(path, USER_FOLDER); }
static bool no_folder(const char *path) { return !path; }

static const Machine WITH_GAME = {.home = "/home/ann", .is_file = no_file, .is_folder = only_user_folder};
static const Machine WITHOUT_GAME = {.home = "/home/ann", .is_file = no_file, .is_folder = no_folder};

static Wizard wizard;

static int made_width(void *context, int size, const char *text)
{
    (void)context;
    return (int)strlen(text) * size / 2;
}
static View view = {.measure = {.width = made_width}};

static void add_file(const char *path)
{
    RomEntry *entry = &wizard.roms[wizard.rom_count++];
    *entry = (RomEntry){.state = ENTRY_WAITING};
    (void)line_put(entry->rom.path, sizeof entry->rom.path, "%s", path);
}

/* Reads the waiting file as a game would, or as no game does. */
static void read_file_as(const Converter *game)
{
    Job job;
    NEED(wizard_next_job(&wizard, &job) && !job.converter, "no file waits");
    memcpy(job.rom.path, job.source, sizeof job.rom.path);
    job.rom.converter = game;
    for (size_t i = 0; game && game->character(i); i++) {
        (void)line_put(job.rom.characters[job.rom.character_count++], ROM_NAME, "%s", game->character(i));
    }
    if (!game) {
        (void)line_put(job.rom.reason, sizeof job.rom.reason, "the file is no Nintendo 64 image");
    }
    wizard_finish_job(&wizard, &job);
}

static const Shape *shown(const char *part)
{
    for (size_t i = 0; i < view.shape_count; i++) {
        if (view.shapes[i].kind == SHAPE_TEXT && strstr(view.shapes[i].text, part)) {
            return &view.shapes[i];
        }
    }
    return nullptr;
}

static bool offers(Act act)
{
    for (size_t i = 0; i < view.target_count; i++) {
        if (view.targets[i].act == act && view.targets[i].enabled) {
            const Area *area = &view.targets[i].area;
            return view_target(&view, area->x + area->w / 2, area->y + area->h / 2) == &view.targets[i];
        }
    }
    return false;
}

static void end(void)
{
    view_free(&view);
    wizard_end(&wizard);
}

static void a_recognized_rom_is_green_and_lists_its_characters(void)
{
    enum { GREEN = 0x16A34A };
    wizard_start(&wizard, &WITH_GAME, "1");
    view_build(&view, &wizard);
    CHECK(shown("Choose ROMs") && shown("No file yet") && offers(ACT_ADD_ROMS) && !offers(ACT_NEXT));
    add_file("/roms/two.z64");
    read_file_as(&turok2_converter);
    view_build(&view, &wizard);
    const Shape *state = shown("Recognized");
    CHECK(state && state->colour == GREEN && strstr(state->text, "10 characters"));
    for (size_t i = 0; turok2_converter.character(i); i++) {
        CHECK(shown(turok2_converter.character(i)));
    }
    CHECK(shown("two.z64") && offers(ACT_NEXT) && offers(ACT_REMOVE_ROM));
    wizard_act(&wizard, ACT_REMOVE_ROM, 0);
    CHECK(!wizard.rom_count && !wizard_can_go_next(&wizard));
    end();
}

static void a_file_of_no_game_is_named_and_brings_nothing(void)
{
    wizard_start(&wizard, &WITH_GAME, "1");
    add_file("/roms/words.z64");
    CHECK(!wizard_can_go_next(&wizard));
    read_file_as(nullptr);
    view_build(&view, &wizard);
    CHECK(shown("Not recognized") && shown("no Nintendo 64 image") && !offers(ACT_NEXT));
    add_file("/roms/one.z64");
    CHECK(!wizard_can_go_next(&wizard)); /* until it is read */
    read_file_as(&turok1_converter);
    CHECK(wizard_can_go_next(&wizard) && wizard_tally(&wizard, false).characters == 4);
    add_file("/roms/one-again.z64");
    read_file_as(&turok1_converter);
    CHECK(wizard.rom_count == 2 && strstr(wizard.notice, "is in the list already"));
    end();
}

static void the_destination_is_found_or_asked_for(void)
{
    wizard_start(&wizard, &WITH_GAME, "1");
    add_file("/roms/one.z64");
    read_file_as(&turok1_converter);
    wizard_act(&wizard, ACT_NEXT, 0);
    view_build(&view, &wizard);
    CHECK(wizard.step == STEP_PLACE && shown("MonkeyWars, installed") && shown(USER_FOLDER) && offers(ACT_BROWSE_PLACE) && offers(ACT_NEXT));
    end();

    wizard_start(&wizard, &WITHOUT_GAME, "1");
    add_file("/roms/one.z64");
    read_file_as(&turok1_converter);
    wizard_act(&wizard, ACT_NEXT, 0);
    view_build(&view, &wizard);
    CHECK(shown("No MonkeyWars was found") && offers(ACT_BROWSE_PLACE) && !offers(ACT_NEXT));
    wizard_act(&wizard, ACT_NEXT, 0);
    CHECK(wizard.step == STEP_PLACE);
    wizard_act(&wizard, ACT_BACK, 0);
    CHECK(wizard.step == STEP_ROMS && wizard.rom_count == 1);
    end();
}

static void install_runs_each_recognized_rom_and_shows_what_became_of_it(void)
{
    Job job;
    wizard_start(&wizard, &WITH_GAME, "1");
    add_file("/roms/one.z64");
    read_file_as(&turok1_converter);
    add_file("/roms/words.z64");
    read_file_as(nullptr);
    add_file("/roms/three.z64");
    read_file_as(&turok3_converter);
    wizard_act(&wizard, ACT_NEXT, 0);
    wizard_act(&wizard, ACT_NEXT, 0);
    view_build(&view, &wizard);
    CHECK(wizard.step == STEP_INSTALL && shown("21 characters from 2 ROMs") && shown("Danielle") && !wizard_next_job(&wizard, &job));
    wizard_act(&wizard, ACT_NEXT, 0);
    CHECK(wizard_next_job(&wizard, &job) && job.converter == &turok1_converter && !strcmp(job.user, USER_FOLDER) &&
          !strcmp(job.source, "/roms/one.z64"));
    wizard_close(&wizard);
    view_build(&view, &wizard);
    CHECK(!wizard.quit && !offers(ACT_CANCEL) && !offers(ACT_BACK) && !offers(ACT_NEXT) && shown("Installing"));
    job.good = true;
    wizard_finish_job(&wizard, &job);
    CHECK(wizard_next_job(&wizard, &job) && job.converter == &turok3_converter);
    job.good = false;
    (void)line_put(job.message, sizeof job.message, "the disk is full");
    wizard_finish_job(&wizard, &job);
    CHECK(!wizard_next_job(&wizard, &job) && wizard.phase == PHASE_DONE && wizard_tally(&wizard, true).characters == 4);
    view_build(&view, &wizard);
    CHECK(shown("Not Everything Was Installed") && shown("4 of 21 characters") && shown("the disk is full") && !shown("words.z64"));
    wizard_confirm(&wizard);
    CHECK(wizard.quit);
    end();
}

/* This release brings characters alone, so no page speaks of anything else. */
static void no_page_speaks_of_anything_but_characters(void)
{
    static const char *const other[] = {"weapon", "Weapon", "pickup", "Pickup", "arena", "Arena", "level", "Level", "map", "Map", "music", "Music"};
    size_t count;
    const Converter *const games[] = {&turok1_converter, &turok2_converter, &turok3_converter, &gtasa_converter};
    wizard_start(&wizard, &WITH_GAME, "1");
    for (size_t i = 0; i < COUNT(games); i++) {
        add_file(text("/roms/%s", games[i]->id));
        read_file_as(games[i]);
    }
    for (count = 0; count < STEPS; count++) {
        view_build(&view, &wizard);
        for (size_t i = 0; i < COUNT(other); i++) {
            CHECK(!shown(other[i]));
        }
        wizard_act(&wizard, ACT_NEXT, 0);
    }
    CHECK(wizard.phase == PHASE_RUNNING && wizard_tally(&wizard, false).characters == 33);
    end();
}

static void a_long_list_scrolls_within_its_ends(void)
{
    wizard_start(&wizard, &WITH_GAME, "1");
    const Converter *const games[] = {&turok3_converter, &turok2_converter, &turok1_converter, &gtasa_converter};
    for (size_t i = 0; i < COUNT(games); i++) {
        add_file(text("/roms/%s", games[i]->id));
        read_file_as(games[i]);
    }
    wizard.scroll = 100000;
    view_build(&view, &wizard);
    int most = wizard.scroll;
    CHECK(most > 0 && most < 2000);
    wizard.scroll = -5;
    view_build(&view, &wizard);
    CHECK(!wizard.scroll);
    end();
}

static void put_file(const char *path)
{
    FILE *file = fopen(path, "wb");
    NEED(file && !fclose(file), "%s cannot be written", path);
}

static void the_browser_adds_the_marked_files_and_takes_a_folder_of_the_game(void)
{
    char folder[] = "/tmp/modinstaller-browse-XXXXXX";
    NEED(mkdtemp(folder), "no folder for the test");
    const char *const files[] = {text("%s/b.z64", folder), text("%s/A.N64", folder), text("%s/notes.txt", folder)};
    const char *inner = text("%s/game", folder), *packs = text("%s/packs", inner);
    for (size_t i = 0; i < COUNT(files); i++) {
        put_file(files[i]);
    }
    NEED(!mkdir(inner, 0777) && !mkdir(packs, 0777), "no folder for the game");
    Machine machine = *machine_here();
    machine.home = folder;
    machine.data_home = folder;
    machine.beside = nullptr;
    wizard_start(&wizard, &machine, "1");
    wizard_act(&wizard, ACT_ADD_ROMS, 0);
    CHECK(wizard.browser.count == 3 && !strcmp(wizard.browser.items[0].name, "game") && !strcmp(wizard.browser.items[1].name, "A.N64"));
    CHECK(!wizard_can_take(&wizard));
    wizard_act(&wizard, ACT_PICK_ENTRY, 1);
    wizard_act(&wizard, ACT_PICK_ENTRY, 2);
    view_build(&view, &wizard);
    CHECK(shown("Add 2 ROMs") && offers(ACT_TAKE));
    wizard_confirm(&wizard);
    CHECK(!wizard.browsing && wizard.rom_count == 2 && !strcmp(wizard.roms[1].rom.path, files[0]));
    read_file_as(&turok1_converter);
    read_file_as(&turok2_converter);
    wizard_act(&wizard, ACT_NEXT, 0);
    wizard_act(&wizard, ACT_BROWSE_PLACE, 0);
    CHECK(wizard.browser.count == 1);
    wizard_act(&wizard, ACT_TAKE, 0);
    CHECK(wizard.browsing && strstr(wizard.browser.problem, "holds no MonkeyWars"));
    wizard_act(&wizard, ACT_PICK_ENTRY, 0);
    wizard_act(&wizard, ACT_TAKE, 0);
    CHECK(!wizard.browsing && wizard.place != NO_PLACE && !strcmp(wizard.places[wizard.place].folder, inner) && wizard_can_go_next(&wizard));
    end();
    for (size_t i = 0; i < COUNT(files); i++) {
        (void)unlink(files[i]);
    }
    (void)rmdir(packs);
    (void)rmdir(inner);
    CHECK(!rmdir(folder));
}

static void a_job_that_fails_ends_with_its_reason(void)
{
    static Job job;
    job = (Job){.source = "/tmp/modinstaller-no-such-file.z64", .converter = &turok1_converter, .user = "/tmp"};
    jmp_buf *before = fail_trap;
    job_run(&job);
    CHECK(!job.good && strstr(job.message, "no-such-file") && fail_trap == before);
}

#define TEST(name) {#name, name}
TestList wizard_tests(void)
{
    static const Test tests[] = {TEST(a_recognized_rom_is_green_and_lists_its_characters), TEST(a_file_of_no_game_is_named_and_brings_nothing),
                                 TEST(the_destination_is_found_or_asked_for), TEST(install_runs_each_recognized_rom_and_shows_what_became_of_it),
                                 TEST(no_page_speaks_of_anything_but_characters), TEST(a_long_list_scrolls_within_its_ends),
                                 TEST(the_browser_adds_the_marked_files_and_takes_a_folder_of_the_game), TEST(a_job_that_fails_ends_with_its_reason)};
    return (TestList){tests, COUNT(tests)};
}
