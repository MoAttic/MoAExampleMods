/* Where MonkeyWars stands on Linux and on Windows, portable and installed. The machines are made up, so both are tested everywhere. */
#include "install/places.h"
#include "test.h"

/* What the made machine holds. A folder ends with its separator. */
static const char *const *held;

static bool holds(const char *path, bool folder)
{
    size_t size = strlen(path);
    for (size_t i = 0; held[i]; i++) {
        size_t length = strlen(held[i]);
        bool is_folder = strchr("/\\", held[i][length - 1]) != nullptr;
        if (is_folder == folder && length - is_folder == size && !strncmp(held[i], path, size)) {
            return true;
        }
    }
    return false;
}

static bool is_file(const char *path) { return holds(path, false); }
static bool is_folder(const char *path) { return holds(path, true); }

static Machine linux_machine(const char *const *files)
{
    held = files;
    return (Machine){.beside = "/home/ann/Downloads/mods", .home = "/home/ann", .is_file = is_file, .is_folder = is_folder};
}

static Machine windows_machine(const char *const *files)
{
    held = files;
    return (Machine){.windows = true, .beside = "C:\\Users\\Ann\\Downloads", .home = "C:\\Users\\Ann",
                     .app_data = "C:\\Users\\Ann\\AppData\\Roaming", .local_app_data = "C:\\Users\\Ann\\AppData\\Local",
                     .program_files = {"C:\\Program Files", "C:\\Program Files (x86)"}, .is_file = is_file, .is_folder = is_folder};
}

static bool is_place(const Destination *place, PlaceMode mode, bool ready, const char *folder)
{
    if (place->mode != mode || place->ready != ready || strcmp(place->folder, folder) != 0) {
        printf("the place is %d %d %s\n", place->mode, place->ready, place->folder);
        return false;
    }
    return true;
}

#define FILES(...) ((const char *const[]){__VA_ARGS__, nullptr})

static void an_installed_game_on_linux_has_its_files_in_the_data_folder(void)
{
    Destination found[PLACES];
    Machine machine = linux_machine(FILES("/usr/lib/games/monkeywars/monkeywars", "/home/ann/.local/share/monkeywars/"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_INSTALLED, true, "/home/ann/.local/share/monkeywars"));

    machine = linux_machine(FILES("/data/ann/monkeywars/", "/home/ann/.local/share/monkeywars/"));
    machine.data_home = "/data/ann";
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_INSTALLED, true, "/data/ann/monkeywars"));

    machine.data_home = "ann"; /* a relative one counts as none */
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_INSTALLED, true, "/home/ann/.local/share/monkeywars"));
}

static void a_portable_game_on_linux_keeps_its_files_beside_it(void)
{
    Destination found[PLACES];
    Machine machine = linux_machine(FILES("/home/ann/Downloads/mods/monkeywars.bin", "/home/ann/Downloads/mods/portable.txt",
                                          "/home/ann/Downloads/mods/user/"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_PORTABLE, true, "/home/ann/Downloads/mods/user"));

    /* the installer lies in a folder of the game */
    machine = linux_machine(FILES("/home/ann/Downloads/monkeywars", "/home/ann/Downloads/portable.txt", "/home/ann/Downloads/user/"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_PORTABLE, true, "/home/ann/Downloads/user"));

    /* the setup of the game puts a portable one where an installed one keeps its files */
    machine = linux_machine(FILES("/home/ann/.local/share/monkeywars/", "/home/ann/.local/share/monkeywars/monkeywars",
                                  "/home/ann/.local/share/monkeywars/portable.txt", "/home/ann/.local/share/monkeywars/user/"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_PORTABLE, true, "/home/ann/.local/share/monkeywars/user"));
}

static void an_installed_game_on_windows_has_its_files_in_the_roaming_data(void)
{
    Destination found[PLACES];
    Machine machine = windows_machine(FILES("C:\\Program Files\\MonkeyWars\\monkeywars.exe", "C:\\Users\\Ann\\AppData\\Roaming\\monkeywars\\"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_INSTALLED, true, "C:\\Users\\Ann\\AppData\\Roaming\\monkeywars"));

    machine = windows_machine(FILES("C:\\Users\\Ann\\AppData\\Local\\monkeywars\\")); /* the game reads no pack there */
    CHECK(!places_find(&machine, found));
}

static void a_portable_game_on_windows_is_found_where_it_was_set_up(void)
{
    Destination found[PLACES];
    Machine machine = windows_machine(FILES("D:\\Games\\MonkeyWars\\monkeywars.exe", "D:\\Games\\MonkeyWars\\portable.txt",
                                            "D:\\Games\\MonkeyWars\\user\\", "C:\\Users\\Ann\\AppData\\Roaming\\monkeywars\\"));
    machine.registered[0] = machine.registered[1] = "D:\\Games\\MonkeyWars\\"; /* both entries name it, and it is listed once */
    CHECK(places_find(&machine, found) == 2);
    CHECK(is_place(&found[0], PLACE_PORTABLE, true, "D:\\Games\\MonkeyWars\\user"));
    CHECK(is_place(&found[1], PLACE_INSTALLED, true, "C:\\Users\\Ann\\AppData\\Roaming\\monkeywars"));

    machine = windows_machine(FILES("C:\\Program Files (x86)\\MonkeyWars\\monkeywars.exe", "C:\\Program Files (x86)\\MonkeyWars\\portable.txt",
                                    "C:\\Program Files (x86)\\MonkeyWars\\user\\"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_PORTABLE, true, "C:\\Program Files (x86)\\MonkeyWars\\user"));
}

static void a_game_that_never_ran_is_listed_and_not_ready(void)
{
    Destination found[PLACES];
    Machine machine = linux_machine(FILES("/usr/lib/games/monkeywars/monkeywars"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_INSTALLED, false, "/home/ann/.local/share/monkeywars"));
    machine = windows_machine(FILES("C:\\Users\\Ann\\Downloads\\monkeywars.exe", "C:\\Users\\Ann\\Downloads\\portable.txt"));
    CHECK(places_find(&machine, found) == 1 && is_place(found, PLACE_PORTABLE, false, "C:\\Users\\Ann\\Downloads\\user"));
    machine = linux_machine(FILES("/etc/hosts"));
    CHECK(!places_find(&machine, found));
}

static void a_chosen_folder_has_to_belong_to_the_game(void)
{
    Destination place;
    char reason[256] = "";
    Machine machine = linux_machine(FILES("/opt/mw/monkeywars", "/opt/mw/portable.txt", "/opt/mw/user/", "/opt/new/monkeywars", "/opt/new/portable.txt",
                                          "/srv/own/packs/", "/opt/program/monkeywars", "/home/ann/.local/share/monkeywars/"));
    CHECK(place_of(&machine, "/opt/mw", &place, reason, sizeof reason) && is_place(&place, PLACE_PORTABLE, true, "/opt/mw/user"));
    CHECK(place_of(&machine, "/opt/mw/user", &place, reason, sizeof reason) && is_place(&place, PLACE_PORTABLE, true, "/opt/mw/user"));
    CHECK(place_of(&machine, "/opt/program", &place, reason, sizeof reason) &&
          is_place(&place, PLACE_INSTALLED, true, "/home/ann/.local/share/monkeywars"));
    CHECK(place_of(&machine, "/home/ann/.local/share/monkeywars", &place, reason, sizeof reason) && place.mode == PLACE_INSTALLED);
    CHECK(place_of(&machine, "/srv/own", &place, reason, sizeof reason) && is_place(&place, PLACE_CHOSEN, true, "/srv/own"));
    CHECK(!reason[0]);
    CHECK(!place_of(&machine, "/opt/new", &place, reason, sizeof reason) && strstr(reason, "Start the game once"));
    CHECK(!place_of(&machine, "/etc", &place, reason, sizeof reason) && strstr(reason, "holds no MonkeyWars"));
}

static void a_path_is_taken_apart_on_both_systems(void)
{
    char out[PATH_ROOM];
    CHECK(path_parent(out, "/a/b/") && !strcmp(out, "/a"));
    CHECK(path_parent(out, "/a") && !strcmp(out, "/"));
    CHECK(!path_parent(out, "/") && !path_parent(out, "C:\\") && !path_parent(out, ""));
    CHECK(path_parent(out, "C:\\Games") && !strcmp(out, "C:\\"));
    CHECK(path_join(out, "/", "a", '/') && !strcmp(out, "/a"));
    CHECK(path_join(out, "C:\\Games\\", "a", '\\') && !strcmp(out, "C:\\Games\\a"));
    CHECK(!strcmp(path_name("C:\\Games\\a.z64"), "a.z64") && !strcmp(path_name("a"), "a"));
}

#define TEST(name) {#name, name}
TestList places_tests(void)
{
    static const Test tests[] = {TEST(an_installed_game_on_linux_has_its_files_in_the_data_folder),
                                 TEST(a_portable_game_on_linux_keeps_its_files_beside_it),
                                 TEST(an_installed_game_on_windows_has_its_files_in_the_roaming_data),
                                 TEST(a_portable_game_on_windows_is_found_where_it_was_set_up), TEST(a_game_that_never_ran_is_listed_and_not_ready),
                                 TEST(a_chosen_folder_has_to_belong_to_the_game), TEST(a_path_is_taken_apart_on_both_systems)};
    return (TestList){tests, COUNT(tests)};
}
