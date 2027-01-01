/* What a host does at its start, from a terminal: modinstaller --roms <folder> --user <the user folder of the game>
 * With --report <file> it also counts the assets of the Turok packs and installs none whose counts fell. */
#include <stdio.h>
#include <stdlib.h>

#include "core/parallel.h"
#include "disc/disc.h"
#include "install/install.h"
#include "install/seen.h"

#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#endif

/* Only a build with maps bakes light, so only that one takes a number of threads. */
#if MODINSTALLER_MAPS
static const char JOBS[] = "--jobs", JOBS_USAGE[] = "--jobs <number> sets how many threads bake the light of a pack, all cores when left out.\n";
#else
static const char JOBS[] = "", JOBS_USAGE[] = "";
#endif

static int usage(FILE *out)
{
    (void)fprintf(out,
                  "Makes packs from the cartridge and disc images in a folder, for each pack that is missing or out of date.\n\n"
                  "modinstaller --roms <folder> --user <the user folder of the game> [--report <file>]\n"
                  "modinstaller --look <image>\n\n"
                  "--report <file> writes how many assets of the three Turok cartridges are read, empty and unread. It installs no pack\n"
                  "with a count below catalogs/asset-counts.json.\n"
                  "--look <image> says what a file is, with what an edition in the table of its game is known by.\n%s",
                  JOBS_USAGE);
    return out == stdout ? 0 : 2;
}

/* Prints a line for each tenth of the bar. */
static bool show(const MoaModsProgress *progress, void *context)
{
    static const char *const names[] = {"Reading", "Unpacking", "Writing", "Checking", "Building index"};
    int *shown = context, tenth = (int)(progress->fraction * 10);
    if (tenth > *shown) {
        *shown = tenth;
        (void)printf("%3d%% %s: %s %s\n", 10 * tenth, progress->rom ? progress->rom->id : "scan", names[progress->activity],
                     progress->file ? progress->file : "");
        (void)fflush(stdout);
    }
    return true;
}

static int work(const MoaModsFolders *folders, const char *report)
{
    Ledger ledger = {.baseline = ledger_baseline};
    Shelf shelf = *shelf_here();
    shelf.ledger = report ? &ledger : nullptr;
    static MoaModsScan scan;
    int shown = -1;
    MoaModsStatus status = shelf_scan(&shelf, folders, show, &shown, &scan);
    if (status != MOA_MODS_OK) {
        (void)fprintf(stderr, "modinstaller: %s\n", scan.message);
        return 1;
    }
    (void)printf("%zu packs are up to date, %zu images wait\n", scan.current, scan.count);
    shown = -1;
    status = shelf_install(&shelf, folders, &scan, show, &shown);
    for (size_t i = 0; i < scan.count; i++) {
        const MoaModsRom *rom = &scan.roms[i];
        if (rom->state == MOA_MODS_INSTALLED) {
            (void)printf("%s (%s) from %s: %s, %u files, %llu bytes\n", rom->id, rom->serial, rom->path, rom->pack_path, rom->assets,
                         (unsigned long long)rom->bytes);
        } else {
            (void)fprintf(stderr, "modinstaller: %s from %s: %s\n", rom->id, rom->path, rom->message);
        }
    }
    if (report) {
        char message[MOA_MODS_MESSAGE_BYTES];
        if (shelf_report(&shelf, folders->user, report, message) != MOA_MODS_OK) {
            (void)fprintf(stderr, "modinstaller: %s\n", message);
            return 1;
        }
        (void)printf("The counts of the assets are in %s\n", report);
    }
    return status != MOA_MODS_OK;
}

static void tell_disc(void *context)
{
    const char *path = context;
    Disc *disc = disc_open(path);
    const char *boot = disc_boot(disc);
    (void)printf("volume %s\nboot %s\nmark %s\nsectors %zu\nsha256 %s\n", disc->volume, boot ? boot : "-", disc_mark(disc), disc->sectors,
                 disc_prove(disc));
}

static int look(char *path)
{
    static const char *const answers[] = {[MOA_MODS_OK] = "makes a pack", [MOA_MODS_UNKNOWN] = "is no image of a game here",
                                          [MOA_MODS_UNSUPPORTED] = "makes no pack", [MOA_MODS_DAMAGED] = "makes no pack"};
    static MoaModsRom rom;
    const MoaModsStatus status = moa_mods_identify(path, &rom);
    if (status == MOA_MODS_FAILED) {
        (void)fprintf(stderr, "modinstaller: %s\n", rom.message);
        return 1;
    }
    (void)printf("%s %s %s %s\n", path_name(path), answers[status], rom.id ? rom.serial : "", rom.message);
    const ImageFacts facts = image_look(path);
    if (facts.cart) {
        (void)printf("cartridge %s revision %d\nsha256 %s\n", facts.cart, facts.revision, facts.key);
    } else if (facts.volume && !run_trapped(tell_disc, path)) {
        (void)fprintf(stderr, "modinstaller: %s\n", fail_message);
        return 1;
    }
    return 0;
}

static int start(int count, char **arguments)
{
    if (count == 3 && !strcmp(arguments[1], "--look")) {
        return look(arguments[2]);
    }
    MoaModsFolders folders = {0};
    const char *jobs = nullptr, *report = nullptr;
    for (int i = 1; i < count; i++) {
        const char *name = arguments[i];
        if (!strcmp(name, "--help")) {
            return usage(stdout);
        }
        const char **value = !strcmp(name, "--roms")        ? &folders.roms
                             : !strcmp(name, "--user")      ? &folders.user
                             : !strcmp(name, "--report")    ? &report
                             : *JOBS && !strcmp(name, JOBS) ? &jobs
                                                            : nullptr;
        if (!value || i + 1 == count) {
            (void)fprintf(stderr, "modinstaller: %s is no argument, or its value is missing\n", name);
            return usage(stderr);
        }
        *value = arguments[++i];
    }
    const long threads = jobs ? strtol(jobs, nullptr, 10) : 0;
    if (!folders.roms || !folders.user || (jobs && threads <= 0) || (report && !*report)) {
        return usage(stderr);
    }
    parallel_limit((size_t)threads);
    return work(&folders, report);
}

#ifdef _WIN32
/* Windows hands the arguments over as UTF-8 only when it is asked for the wide ones. */
int main(void)
{
    int count = 0;
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), &count);
    char **arguments = calloc((size_t)count + 1, sizeof *arguments);
    for (int i = 0; wide && arguments && i < count; i++) {
        int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        arguments[i] = calloc((size_t)size + 1, 1);
        if (!arguments[i] || !WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, arguments[i], size, nullptr, nullptr)) {
            return 1;
        }
    }
    return wide && arguments ? start(count, arguments) : 1;
}
#else
int main(int count, char **arguments) { return start(count, arguments); }
#endif
