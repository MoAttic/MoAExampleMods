/* The scan of the folders of a player and the install of what it finds, with made games in a folder of the test. */
#include <stdlib.h>
#include <unistd.h>

#include "core/sha256.h"
#include "core/zip.h"
#include "games/games.h"
#include "install/install.h"
#include "disc/disc.h"
#include "install/seen.h"
#include "made_disc.h"
#include "name_gate.h"
#include "test.h"

/* A game with two editions and a demo, and one with a disc. */
enum { OTHER_REGION = 0x1800, DEMO = 0x1400 }; /* the bytes of their images */
static Edition cartridge_editions[] = {{.serial = "NUS-NTST-EUR", .revision = 2},
                                       {.serial = "NUS-NTSE-USA"},
                                       {.serial = "NUS-NTSY-USA", .refusal = "a demo, which lacks most of the game"}};
static Edition disc_editions[] = {{.serial = "SLUS-00000"}};
static const char *const CARTS[] = {"NTS"};
static const Converter CARTRIDGE = {.id = "one", .version = "1", .title = "One", .ending = "rompack", .editions = cartridge_editions,
                                    .edition_count = COUNT(cartridge_editions), .carts = CARTS, .cart_count = COUNT(CARTS)};
static const Converter DISC_GAME = {.id = "two", .version = "1", .title = "Two", .ending = "rompack", .editions = disc_editions,
                                    .edition_count = COUNT(disc_editions), .volume = "MADE"};
static Bytes disc_image(void) { return made_iso("MADE", "one"); }
static const Converter *const GAMES[] = {&CARTRIDGE, &DISC_GAME};

static const char *refused_game; /* whose pack cannot be made */

static int made_pictures; /* how many the lists of a pack count, or 0 for a pack without lists */

static void add_lists(Pack *pack)
{
    Json *row = JSON_NEW({"overlay", json_text("overlays/made/made")});
    const char *const lists[][2] = {
        {"levels", "\"metres_per_unit\": 1, \"player_collision_radius\": 1, \"archives\": 0, \"arenas\": 0, \"refused\": 0, \"levels\": []"},
        {"figures", "\"objects\": 0, \"figures\": 0, \"moves\": 0, \"empty\": 0, \"unread\": 0, \"rows\": []"},
        {"pictures", text("\"pictures\": %d, \"written\": %d, \"empty\": 0, \"rows\": []", made_pictures, made_pictures)},
        {"shapes", "\"objects\": 0, \"shapes\": 0, \"written\": 0, \"empty\": 0, \"rows\": []"},
        {"sounds", "\"rate\": 22050, \"effects\": [], \"instruments\": []"}};
    for (size_t i = 0; i < COUNT(lists); i++) {
        pack_add_from(pack, text("data/%s/%s.json", pack->id, lists[i][0]),
                      bytes_text(text("{\"schema\": \"modinstaller.%s/1\", %s}", lists[i][0], lists[i][1])), row);
    }
}

static Bytes made_build(const Converter *game, const char *source)
{
    FileFacts facts;
    NEED(file_facts(source, &facts), "the image is gone");
    NEED(!refused_game || strcmp(refused_game, game->id) != 0, "the image has a surprise");
    Source read = made_source();
    json_set(read.identity, "sha256", json_text(game->editions[0].sha256));
    Pack pack = pack_new(game->id, &read, game->id, game->version);
    for (int i = 0; i < 20; i++) {
        pack_add_from(&pack, text("textures/%s/%d.png", game->id, i), bytes_text("x"), JSON_NEW({"overlay", json_text("overlays/made/made")}));
    }
    if (made_pictures) {
        add_lists(&pack);
    }
    pack_finish(&pack);
    return pack_archive(&pack);
}

static const Shelf SHELF = {GAMES, COUNT(GAMES), made_build, installer_build, nullptr};

/* What a host saw. */
typedef struct {
    size_t calls, rows, stop_at; /* the call that stops the work, or 0 */
    const MoaModsRom *row;
    float last;
    bool wrong, seen[5];
} Host;

/* Holds each report against the rules of the extraction screen of MoTech. */
static bool watch(const MoaModsProgress *told, void *context)
{
    Host *host = context;
    const bool counted = told->activity != MOA_MODS_WRITING, named = told->activity != MOA_MODS_INDEXING;
    const bool good = (counted ? told->total > 0 && told->done <= told->total && told->rate == 0 : !told->total && !told->done) &&
                      named == (told->file != nullptr) && told->fraction >= host->last && told->fraction <= 1;
    host->wrong = host->wrong || !good;
    host->last = told->fraction;
    host->rows += told->rom && told->rom != host->row;
    host->row = told->rom;
    host->seen[told->activity] = true;
    return ++host->calls != host->stop_at;
}

typedef struct {
    char top[32];
    const char *roms, *extra, *user;
    MoaModsFolders folders;
} Home;

static void write_file(const char *path, Bytes data)
{
    FILE *file = file_open(path, FILE_TO_WRITE);
    bool whole = fwrite(data.data, 1, data.size, file) == data.size;
    NEED(!fclose(file) && whole, "a file of the test cannot be written");
}

static Home *open_home(void)
{
    Home *out = mem(1, sizeof *out);
    refused_game = nullptr;
    made_pictures = 0;
    memcpy(out->top, "/tmp/moa-mods-test-XXXXXX", 26);
    NEED(mkdtemp(out->top), "no folder for the test");
    out->roms = text("%s/roms", out->top);
    out->extra = text("%s/extra", out->top);
    out->user = text("%s/user", out->top);
    folder_make(out->roms);
    folder_make(out->extra);
    folder_make(out->user);
    out->folders = (MoaModsFolders){.roms = out->roms, .extra_roms = out->extra, .user = out->user};
    static const size_t sizes[] = {0x1000, OTHER_REGION, DEMO};
    for (size_t i = 0; i < COUNT(sizes); i++) {
        cartridge_editions[i].sha256 = sha256_text(made_cartridge(sizes[i]));
    }
    const char *path = text("%s/disc.chd", out->extra);
    write_file(path, disc_image());
    disc_editions[0].sha256 = sha256_text(disc_image());
    disc_editions[0].mark = disc_mark(disc_open(path));
    store_close_all();
    file_delete(path);
    return out;
}

static void close_home(const Home *home)
{
    static const char *const files[] = {"roms/a.z64", "roms/b.zip", "roms/notes.txt", "roms/other.z64", "extra/disc.chd", "extra/disc.iso",
                                        "user/cache/moa_example_mods.seen", "user/packs/one/one.rompack", "user/packs/two/two.rompack",
                                        "report.json"};
    static const char *const folders[] = {"roms", "extra", "user/cache", "user/packs/one", "user/packs/two", "user/packs", "user", "."};
    for (size_t i = 0; i < COUNT(files); i++) {
        file_delete(text("%s/%s", home->top, files[i]));
    }
    for (size_t i = 0; i < COUNT(folders); i++) {
        (void)rmdir(i + 1 < COUNT(folders) ? text("%s/%s", home->top, folders[i]) : home->top);
    }
    FileFacts facts;
    CHECK(!file_facts(home->top, &facts)); /* so nothing else was written */
}

static void fill_home(const Home *home)
{
    write_file(text("%s/a.z64", home->roms), made_cartridge(0x1000));
    write_file(text("%s/disc.chd", home->extra), made_chd(disc_image()));
    write_file(text("%s/notes.txt", home->roms), bytes_text("no image"));
    write_file(text("%s/other.z64", home->roms), made_cartridge(0x2000)); /* a cartridge of another game */
}

static MoaModsScan scan;

static void what_is_found_is_installed_once(void)
{
    const Home *home = open_home();
    fill_home(home);
    Host host = {0};
    CHECK(shelf_scan(&SHELF, &home->folders, watch, &host, &scan) == MOA_MODS_OK && scan.count == 2 && !scan.current && !host.rows && !host.wrong);
    CHECK(!strcmp(scan.roms[0].id, "one") && !strcmp(scan.roms[0].path, text("%s/a.z64", home->roms)) && scan.roms[0].state == MOA_MODS_PENDING);
    CHECK(!strcmp(scan.roms[1].id, "two") && !strcmp(scan.roms[1].serial, "SLUS-00000") && !strcmp(scan.roms[1].title, "Two"));

    host = (Host){0};
    CHECK(shelf_install(&SHELF, &home->folders, &scan, watch, &host) == MOA_MODS_OK && host.rows == 2 && !host.wrong && host.last == 1);
    CHECK(host.seen[MOA_MODS_UNPACKING] && host.seen[MOA_MODS_INDEXING] && host.seen[MOA_MODS_WRITING]);
    const char *place = text("%s/packs/one/one.rompack", home->user);
    FileFacts facts;
    CHECK(scan.roms[0].state == MOA_MODS_INSTALLED && !strcmp(scan.roms[0].pack_path, place) && scan.roms[0].assets == 21);
    CHECK(file_facts(place, &facts) && facts.size == scan.roms[0].bytes && zip_read(read_file(place)).count == 21);
    CHECK(folder_files(text("%s/packs/one", home->user)).count == 1 && folder_files(home->roms).count == 3); /* the images stay */

    host = (Host){0};
    CHECK(shelf_scan(&SHELF, &home->folders, watch, &host, &scan) == MOA_MODS_OK && !scan.count && scan.current == 2 && !host.calls);
    close_home(home);
}

static void a_pack_of_another_build_or_a_damaged_one_is_made_again(void)
{
    const Home *home = open_home();
    fill_home(home);
    Host host = {0};
    CHECK(shelf_scan(&SHELF, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK &&
          shelf_install(&SHELF, &home->folders, &scan, nullptr, nullptr) == MOA_MODS_OK);
    const Shelf newer = {GAMES, COUNT(GAMES), made_build, "another build", nullptr};
    CHECK(shelf_scan(&newer, &home->folders, watch, &host, &scan) == MOA_MODS_OK && scan.count == 2 && !host.calls); /* no file is read again */

    const char *place = text("%s/packs/two/two.rompack", home->user);
    Bytes whole = read_file(place);
    write_file(place, cut(whole, 0, whole.size / 2));
    write_file(text("%s.new", place), bytes_text("cut off"));
    CHECK(shelf_scan(&SHELF, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && scan.count == 1 && scan.current == 1 &&
          !strcmp(scan.roms[0].id, "two"));
    CHECK(shelf_install(&SHELF, &home->folders, &scan, nullptr, nullptr) == MOA_MODS_OK && same_bytes(read_file(place), whole));
    close_home(home);
}

static void a_changed_file_is_looked_at_again(void)
{
    const Home *home = open_home();
    Host host = {0};
    write_file(text("%s/disc.chd", home->extra), made_chd(made_iso("MADE", "another one")));
    CHECK(shelf_scan(&SHELF, &home->folders, watch, &host, &scan) == MOA_MODS_OK && !scan.count && host.seen[MOA_MODS_CHECKING]);
    host = (Host){0};
    CHECK(shelf_scan(&SHELF, &home->folders, watch, &host, &scan) == MOA_MODS_OK && !scan.count && !host.calls);
    write_file(text("%s/disc.chd", home->extra), made_chd(disc_image()));
    CHECK(shelf_scan(&SHELF, &home->folders, watch, &host, &scan) == MOA_MODS_OK && scan.count == 1 && host.calls);
    write_file(text("%s/cache/moa_example_mods.seen", home->user), bytes_text("of no use\n"));
    host = (Host){0};
    CHECK(shelf_scan(&SHELF, &home->folders, watch, &host, &scan) == MOA_MODS_OK && scan.count == 1 && host.calls);
    close_home(home);
}

static void an_image_that_is_refused_does_not_stop_the_others(void)
{
    const Home *home = open_home();
    fill_home(home);
    CHECK(shelf_scan(&SHELF, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && scan.count == 2);
    refused_game = "one";
    jmp_buf *before = fail_trap;
    CHECK(shelf_install(&SHELF, &home->folders, &scan, nullptr, nullptr) == MOA_MODS_FAILED && fail_trap == before);
    CHECK(scan.roms[0].state == MOA_MODS_REFUSED && strstr(scan.roms[0].message, "has a surprise"));
    CHECK(scan.roms[1].state == MOA_MODS_INSTALLED && !scan.roms[1].message[0]);
    refused_game = nullptr;
    CHECK(shelf_install(&SHELF, &home->folders, &scan, nullptr, nullptr) == MOA_MODS_OK && scan.roms[0].state == MOA_MODS_INSTALLED);
    close_home(home);
}

#define NO_ASSETS "{\"read\": 0, \"empty\": 0, \"unread\": 0}"
static Bytes made_baseline(void)
{
    return bytes_text("{\"schema\": \"modinstaller.asset-counts/1\", \"packs\": {\"one\": {\"level\": " NO_ASSETS ", \"move\": " NO_ASSETS
                      ", \"picture\": {\"read\": 4, \"empty\": 0, \"unread\": 0}, \"shape\": " NO_ASSETS ", \"sound\": " NO_ASSETS "}}}");
}

static int64_t reported_pictures(const char *path)
{
    const Json *packs = json_get(json_read(read_file(path), path), "packs");
    return packs->count == 1 ? json_get_int(json_get(json_get(packs, "one"), "picture"), "read") : -1;
}

static void a_pack_whose_counts_fell_is_not_installed(void)
{
    const Home *home = open_home();
    fill_home(home);
    Ledger ledger = {.baseline = made_baseline};
    const Shelf shelf = {GAMES, COUNT(GAMES), made_build, installer_build, &ledger};
    const char *path = text("%s/report.json", home->top);
    char message[MOA_MODS_MESSAGE_BYTES];
    FileFacts facts;
    CHECK(shelf_report(&shelf, home->user, path, message) == MOA_MODS_FAILED && strstr(message, "the pack one is not up to date") &&
          !file_facts(path, &facts));

    made_pictures = 3;
    CHECK(shelf_scan(&shelf, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && scan.count == 2);
    CHECK(shelf_install(&shelf, &home->folders, &scan, nullptr, nullptr) == MOA_MODS_FAILED);
    CHECK(scan.roms[0].state == MOA_MODS_REFUSED && strstr(scan.roms[0].message, "picture read fell from 4 to 3"));
    CHECK(scan.roms[1].state == MOA_MODS_INSTALLED && !folder_files(text("%s/packs/one", home->user)).count);
    CHECK(shelf_report(&shelf, home->user, path, message) == MOA_MODS_OK && reported_pictures(path) == 3);

    made_pictures = 4;
    CHECK(shelf_install(&shelf, &home->folders, &scan, nullptr, nullptr) == MOA_MODS_OK);
    CHECK(shelf_report(&shelf, home->user, path, message) == MOA_MODS_OK && reported_pictures(path) == 4);
    const Bytes first = read_file(path);

    ledger = (Ledger){.baseline = made_baseline}; /* a later run finds the pack up to date and counts it as it is installed */
    CHECK(shelf_scan(&shelf, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && !scan.count && !ledger.count);
    CHECK(shelf_report(&shelf, home->user, path, message) == MOA_MODS_OK && same_bytes(read_file(path), first));
    CHECK(shelf_report(&SHELF, home->user, path, message) == MOA_MODS_INVALID);
    close_home(home);
}

/* At whichever report the host stops, there is no part of a pack, and the work goes on later. */
static void a_host_may_stop_the_work_at_any_report(void)
{
    const Home *home = open_home();
    fill_home(home);
    Host host = {.stop_at = 1};
    CHECK(shelf_scan(&SHELF, &home->folders, watch, &host, &scan) == MOA_MODS_STOPPED && !scan.count);
    CHECK(shelf_scan(&SHELF, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && scan.count == 2);
    MoaModsStatus status = MOA_MODS_STOPPED;
    size_t stops = 0;
    for (size_t at = 1; status == MOA_MODS_STOPPED && at < 1000; at += 3, stops++) {
        host = (Host){.stop_at = at};
        status = shelf_install(&SHELF, &home->folders, &scan, watch, &host);
        for (size_t i = 0; i < scan.count; i++) {
            const size_t files = folder_files(text("%s/packs/%s", home->user, scan.roms[i].id)).count;
            CHECK(files == (scan.roms[i].state == MOA_MODS_INSTALLED) && scan.roms[i].state != MOA_MODS_REFUSED);
        }
    }
    CHECK(status == MOA_MODS_OK && stops > 10);
    close_home(home);
}

static void a_cartridge_is_known_in_every_form_of_its_file(void)
{
    static const size_t orders[][4] = {{0, 1, 2, 3}, {1, 0, 3, 2}, {3, 2, 1, 0}};
    const Home *home = open_home();
    const Bytes image = made_cartridge(0x1000);
    const char *path = text("%s/b.zip", home->roms);
    static MoaModsRom rom;
    for (size_t i = 0; i < COUNT(orders); i++) {
        uint8_t *other = mem(image.size, 1);
        for (size_t at = 0; at < image.size; at++) {
            other[at] = image.data[at / 4 * 4 + orders[i][at % 4]];
        }
        write_file(path, (Bytes){other, image.size});
        CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_OK && !strcmp(rom.id, "one") && !strcmp(rom.path, path));
        ZipFiles files = {0};
        PUSH(&files, (ZipFile){"game.z64", (Bytes){other, image.size}});
        write_file(path, zip_write(&files));
        CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_OK && !strcmp(rom.serial, "NUS-NTST-EUR"));
        PUSH(&files, (ZipFile){"more.txt", bytes_text("more")});
        write_file(path, zip_write(&files));
        CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_OK && !strcmp(rom.id, "one")); /* a text beside the image is none */
        PUSH(&files, (ZipFile){"more.z64", image});
        write_file(path, zip_write(&files));
        CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_UNKNOWN && !rom.id); /* nothing tells which of two is meant */
    }
    close_home(home);
}

/* Each region and each form of a file is the same game, which is installed once. */
static void editions_of_one_game_make_one_pack(void)
{
    const Home *home = open_home();
    write_file(text("%s/a.z64", home->roms), made_cartridge(OTHER_REGION));
    write_file(text("%s/other.z64", home->roms), made_cartridge(0x1000));
    const MadeFile zipped[] = {{"game.v64", made_cartridge(0x1000)}};
    write_file(text("%s/b.zip", home->roms), made_zip(zipped, 1, false));
    write_file(text("%s/disc.chd", home->extra), made_chd(disc_image()));
    write_file(text("%s/disc.iso", home->extra), disc_image());
    CHECK(shelf_scan(&SHELF, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && scan.count == 2);
    CHECK(!strcmp(scan.roms[0].id, "one") && !strcmp(scan.roms[0].serial, "NUS-NTSE-USA"));
    CHECK(!strcmp(scan.roms[1].id, "two") && !strcmp(scan.roms[1].path, text("%s/disc.chd", home->extra)));
    CHECK(shelf_install(&SHELF, &home->folders, &scan, nullptr, nullptr) == MOA_MODS_OK);
    file_delete(text("%s/a.z64", home->roms)); /* the other region finds the pack that is there */
    CHECK(shelf_scan(&SHELF, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && !scan.count && scan.current == 2);
    close_home(home);
}

static void a_release_without_a_pack_says_why(void)
{
    const Home *home = open_home();
    const char *path = text("%s/a.z64", home->roms);
    static MoaModsRom rom;
    write_file(path, made_cartridge(DEMO));
    CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_UNSUPPORTED && !strcmp(rom.message, "a demo, which lacks most of the game"));
    CHECK(shelf_scan(&SHELF, &home->folders, nullptr, nullptr, &scan) == MOA_MODS_OK && !scan.count);
    write_file(path, made_cartridge(0x2000)); /* it names the id and the revision of the first edition */
    CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_DAMAGED && !strcmp(rom.message, "no good dump of this cartridge") &&
          !strcmp(rom.serial, "NUS-NTST-EUR"));
    uint8_t *other = mem(0x2000, 1);
    memcpy(other, made_cartridge(0x2000).data, 0x2000);
    other[0x3E] = 'J';
    write_file(path, (Bytes){other, 0x2000});
    CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_UNSUPPORTED && !strcmp(rom.message, "this release is not supported"));
    other[0x3B] = 'X';
    write_file(path, (Bytes){other, 0x2000});
    CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_UNKNOWN && !rom.id && !rom.message[0]);
    write_file(path, made_iso("MADE", "another release"));
    CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_UNSUPPORTED && !strcmp(rom.id, "two"));
    write_file(path, made_iso("SOMETHING", "one"));
    CHECK(shelf_identify(&SHELF, path, &rom) == MOA_MODS_UNKNOWN);
    close_home(home);
}

/* What the tables of the games say of themselves. */
static void every_edition_is_told_apart(void)
{
    size_t count;
    const Converter *const *games = converters(&count);
    for (size_t g = 0; g < count; g++) {
        const Converter *game = games[g];
        CHECK(game->edition_count && !game->editions[0].shifts && !game->editions[0].refusal && (game->cart_count != 0) == !game->volume);
        for (size_t i = 0; i < game->edition_count; i++) {
            const Edition *edition = &game->editions[i];
            CHECK(strlen(edition->sha256) == 64 && edition->serial && edition->name && edition_find(game, edition->sha256) == edition);
            CHECK((edition->mark != nullptr) == (game->volume != nullptr) && edition_known(game, edition->mark ? edition->mark : edition->sha256) == edition);
            CHECK(!edition->refusal || strlen(edition->refusal) < 64); /* what the list of a host has room for */
            CHECK(!i || game->volume || edition->refusal || edition->shifts);
        }
    }
}

static void a_wrong_call_is_answered(void)
{
    const Home *home = open_home();
    const MoaModsFolders none = {0}, missing = {.roms = text("%s/none", home->top), .user = text("%s/none", home->top)};
    const MoaModsFolders no_roms = {.roms = text("%s/none", home->top), .user = home->user};
    static MoaModsRom rom;
    CHECK(moa_mods_scan(&none, nullptr, nullptr, &scan) == MOA_MODS_INVALID && moa_mods_scan(nullptr, nullptr, nullptr, &scan) == MOA_MODS_INVALID);
    CHECK(moa_mods_scan(&missing, nullptr, nullptr, &scan) == MOA_MODS_FAILED && strstr(scan.message, "is no folder"));
    CHECK(moa_mods_scan(&no_roms, nullptr, nullptr, &scan) == MOA_MODS_OK && !scan.count);
    CHECK(moa_mods_install(&no_roms, &scan, nullptr, nullptr) == MOA_MODS_OK && moa_mods_install(&no_roms, nullptr, nullptr, nullptr) == MOA_MODS_INVALID);
    CHECK(moa_mods_identify(no_roms.roms, &rom) == MOA_MODS_FAILED && strstr(rom.message, "there is no file"));
    CHECK(moa_mods_identify(nullptr, &rom) == MOA_MODS_INVALID);
    close_home(home);
}

static bool lists(const Converter *game, const char *names)
{
    const char *joined = "";
    for (size_t i = 0; game->character(i); i++) {
        joined = text("%s%s%s", joined, i ? ", " : "", game->character(i));
    }
    if (strcmp(joined, names) != 0) {
        printf("%s lists: %s\n", game->id, joined);
        return false;
    }
    return true;
}

static void each_game_lists_the_characters_of_its_pack(void)
{
    CHECK(lists(&turok1_converter, "Turok, Campaigner, Longhunter, Soldier"));
    CHECK(lists(&turok2_converter, "Turok, Adon, Gant, Flesh Eater, Purr Lin, End Trail, Fireborn, Iggy, Campaigner, Telset"));
    CHECK(lists(&turok3_converter, "Danielle, Joseph, Joshua, Adon, Spawn, Spawn Grunt, Guard, Warrior, Ancient, Scientist, Legionnaire, Magmite, "
                                   "Lost One, Infestoid, Slave, SWAT, Raptor"));
    CHECK(lists(&gtasa_converter, "Carl Johnson, Big Smoke"));
    size_t count;
    const Converter *const *games = converters(&count);
    CHECK(count == MOA_MODS_PACKS && games[0] == &turok1_converter && games[3] == &gtasa_converter);
    for (size_t i = 0; i < count; i++) {
        CHECK(games[i]->editions[0].serial);
    }
}

static void the_name_of_a_path_is_its_last_part(void)
{
    char out[4];
    CHECK(!strcmp(path_name("C:\\Games\\a.z64"), "a.z64") && !strcmp(path_name("/b/a"), "a") && !strcmp(path_name("a"), "a"));
    CHECK(line_put(out, sizeof out, "%d", 123) && !line_put(out, sizeof out, "%d", 1234) && !strcmp(out, "123"));
}

static void an_external_name_has_the_prefix_of_the_library(void)
{
    NameReport good = names_judge("\ncommon.c.o:\n0000000000000010 T moa_mods_text\n0000000000000000 D moa_mods_files\n");
    CHECK(good.names == 2 && !*good.wrong);
    NameReport wrong = names_judge("common.c.o:\n0000000000000010 T text\n0000000000000000 B moa_mods_files\n0000000000000020 R put");
    CHECK(wrong.names == 3 && !strcmp(wrong.wrong, "#define text moa_mods_text\n#define put moa_mods_put\n"));
    CHECK(!names_judge("").names);
}

#define TEST(name) {#name, name}
TestList install_tests(void)
{
    static const Test tests[] = {TEST(what_is_found_is_installed_once), TEST(a_pack_of_another_build_or_a_damaged_one_is_made_again),
                                 TEST(a_changed_file_is_looked_at_again), TEST(an_image_that_is_refused_does_not_stop_the_others),
                                 TEST(a_pack_whose_counts_fell_is_not_installed), TEST(a_host_may_stop_the_work_at_any_report),
                                 TEST(a_cartridge_is_known_in_every_form_of_its_file),
                                 TEST(editions_of_one_game_make_one_pack), TEST(a_release_without_a_pack_says_why), TEST(every_edition_is_told_apart),
                                 TEST(a_wrong_call_is_answered), TEST(each_game_lists_the_characters_of_its_pack),
                                 TEST(the_name_of_a_path_is_its_last_part), TEST(an_external_name_has_the_prefix_of_the_library)};
    return (TestList){tests, COUNT(tests)};
}
