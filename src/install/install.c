#include "install/install.h"

#include <stdatomic.h>

#include "core/assets.h"
#include "core/progress.h"
#include "core/sha256.h"
#include "core/zip.h"
#include "core/store.h"
#include "disc/disc.h"
#include "games/games.h"
#include "install/seen.h"

static const Converter *const CONVERTERS[] = {&turok1_converter, &turok2_converter, &turok3_converter, &gtasa_converter};
static_assert(COUNT(CONVERTERS) == MOA_MODS_PACKS);

const Converter *const *converters(size_t *count)
{
    *count = COUNT(CONVERTERS);
    return CONVERTERS;
}

const Converter *converter_find(const char *id)
{
    const char *ids = "";
    for (size_t i = 0; i < COUNT(CONVERTERS); i++) {
        if (!strcmp(CONVERTERS[i]->id, id)) {
            return CONVERTERS[i];
        }
        ids = text("%s%s%s", ids, i ? ", " : "", CONVERTERS[i]->id);
    }
    fail("no game offers the pack %s, only %s", id, ids);
}

const Shelf *shelf_here(void)
{
    static const Shelf shelf = {CONVERTERS, COUNT(CONVERTERS), pack_build, installer_build, nullptr};
    return &shelf;
}

/* ---- the place of a pack ---- */

static const char *pack_place(const Converter *game, const char *ending, const char *user)
{
    return text("%s/packs/%s/%s.%s", user, game->id, game->id, ending);
}

const char *pack_install(const Converter *game, Bytes archive, const char *user)
{
    FileFacts facts;
    NEED(file_facts(user, &facts) && facts.folder, "%s is no folder", user);
    folder_make(text("%s/packs", user));
    folder_make(text("%s/packs/%s", user, game->id));
    /* The game refuses a folder that holds both kinds of pack. */
    const char *other = pack_place(game, !strcmp(game->ending, "rompack") ? "modpak" : "rompack", user);
    NEED(!file_facts(other, &facts), "%s is in the way of the new %s. Remove it and install again", other, game->ending);
    const char *target = pack_place(game, game->ending, user);
    write_in_one_step(target, archive);
    return target;
}

typedef struct {
    const Shelf *shelf;
    const Converter *game;
    const char *path;
} Installed;

static void check_installed(void *context)
{
    const Installed *pack = context;
    const char *path = text("data/%s/extract-manifest.json", pack->game->id);
    const Json *manifest = json_read(zip_peek(pack->path, path), path), *made_by = json_get(manifest, "converter");
    NEED(!strcmp(json_get_text(made_by, "name"), pack->game->id) && !strcmp(json_get_text(made_by, "build"), pack->shelf->build_id),
         "another build made the pack");
    const Json *source = json_get(manifest, "source");
    NEED(edition_find(pack->game, json_get_text(source, "sha256")) ||
             (json_find(source, "serial") && release_booted(pack->game, json_get_text(source, "serial"))),
         "the pack is from another image");
}

/* A pack that is missing, damaged or of another build is not current. */
static bool is_current(const Shelf *shelf, const Converter *game, const char *user)
{
    Installed pack = {shelf, game, pack_place(game, game->ending, user)};
    FileFacts facts;
    return file_facts(pack.path, &facts) && !facts.folder && run_trapped(check_installed, &pack);
}

/* ---- what a host hears ---- */

typedef struct {
    MoaModsProgressFn progress;
    void *context;
    const MoaModsRom *rom;
    size_t row, rows; /* or the file of a scan and their number */
    bool read;        /* the image was read in parts before its files come */
    bool stopped;
    float last;
} Report;

/* The part of the bar of one pack that each activity fills. */
static double bar_share(Report *report, const WorkStep *step, double done)
{
    switch (step->activity) {
    case MOA_MODS_READING:
        report->read = true;
        return 0.15 * done;
    case MOA_MODS_CHECKING:
        report->read = true;
        return 0.15 + 0.35 * done;
    case MOA_MODS_UNPACKING: {
        /* How many files follow is not known, so each moves the bar a little less than the one before it. */
        const double start = report->read ? 0.5 : 0, files = (double)step->done;
        return start + (0.9 - start) * files / (files + 400);
    }
    case MOA_MODS_INDEXING:
        return 0.9 + 0.03 * done;
    case MOA_MODS_WRITING:
        return 0.93 + 0.07 * done;
    }
    return 0;
}

/* A name as a screen can set it. */
static const char *screen_name(const char *name, char out[static 128])
{
    size_t size = 0;
    for (; name[size] && size < 127; size++) {
        out[size] = name[size] >= ' ' && name[size] <= '~' ? name[size] : '?';
    }
    out[size] = '\0';
    return out;
}

static bool hear(void *context, const WorkStep *step)
{
    Report *report = context;
    if (!report->progress || (!report->rom && step->activity != MOA_MODS_CHECKING)) {
        return true; /* the memory of a scan is no work that a player waits for */
    }
    const bool written = step->activity == MOA_MODS_WRITING;
    const uint64_t done = step->done < UINT32_MAX ? step->done : UINT32_MAX, least = done ? done : 1;
    const uint64_t total = step->total < least ? least : step->total < UINT32_MAX ? step->total : UINT32_MAX;
    const double part = (double)done / (double)total;
    const float whole = (float)(((double)report->row + (report->rom ? bar_share(report, step, part) : part)) / (double)report->rows);
    report->last = whole > report->last ? whole : report->last;
    char name[128];
    const MoaModsProgress told = {.rom = report->rom, .row = report->rom ? report->row : 0, .rows = report->rom ? report->rows : 0,
                                  .activity = step->activity, .file = step->file ? screen_name(step->file, name) : nullptr,
                                  .done = written ? 0 : (uint32_t)done, .total = written ? 0 : (uint32_t)total, .rate = step->rate,
                                  .fraction = report->last < 1 ? report->last : 1};
    report->stopped = !report->progress(&told, report->context);
    return !report->stopped;
}

/* Runs work with the memory of core/common.h, which it gives back, so only one call runs at a time. */
static MoaModsStatus run(Report *report, void (*work)(void *context), void *context)
{
    static atomic_flag busy = ATOMIC_FLAG_INIT;
    if (atomic_flag_test_and_set(&busy)) {
        return MOA_MODS_BUSY;
    }
    const MemMark mark = mem_mark();
    const Listener own = {hear, report};
    listener = &own;
    bool good = run_trapped(work, context);
    listener = nullptr;
    store_close_all();
    assets_forget();
    mem_free_since(mark);
    atomic_flag_clear(&busy);
    return good ? MOA_MODS_OK : report->stopped ? MOA_MODS_STOPPED : MOA_MODS_FAILED;
}

/* ---- the scan ---- */

typedef struct {
    const Shelf *shelf;
    const MoaModsFolders *folders;
    MoaModsScan *out;
    Report *report;
} Scan;

/* A game with the edition that an image is. */
typedef struct {
    const Converter *game;
    const Edition *edition;
    bool release; /* known by its boot program, so its files have yet to be looked for */
} Match;

/* A listed edition comes first. Only a disc that no game lists is a release by its boot program. */
static Match match_of(const Shelf *shelf, const char *key, const char *boot)
{
    for (size_t i = 0; i < shelf->count; i++) {
        const Edition *edition = edition_known(shelf->games[i], key);
        if (edition) {
            return (Match){shelf->games[i], edition, false};
        }
    }
    for (size_t i = 0; i < shelf->count; i++) {
        const Edition *edition = release_booted(shelf->games[i], boot);
        if (edition) {
            return (Match){shelf->games[i], edition, true};
        }
    }
    return (Match){0};
}

typedef struct {
    const Converter *game;
    const char *path;
} Wants;

static void need_files(void *context)
{
    const Wants *wants = context;
    const Disc *disc = disc_open(wants->path);
    for (size_t i = 0; i < wants->game->need_count; i++) {
        NEED(disc_find(disc, wants->game->needs[i]), "the disc has no file %s", wants->game->needs[i]);
    }
}

/* True for a disc that holds every file that its game reads. */
static bool is_whole(const Converter *game, const char *path)
{
    Wants wants = {game, path};
    const MemMark mark = mem_mark();
    const bool good = run_trapped(need_files, &wants);
    store_close_all();
    mem_free_since(mark);
    return good;
}

static void name_rom(MoaModsRom *out, const Match *match, const char *path)
{
    *out = (MoaModsRom){.id = match->game->id, .title = match->game->title, .serial = match->edition->serial};
    NEED(line_put(out->path, sizeof out->path, "%s", path), "the path %s is too long", path);
}

/* The files of both folders as they are now, each with its digest where the memory has it. */
static Seen list_files(const MoaModsFolders *folders, const Seen *memory)
{
    Seen out = {0};
    const char *const both[] = {folders->roms, folders->extra_roms};
    for (size_t i = 0; i < COUNT(both); i++) {
        const Names names = both[i] ? folder_files(both[i]) : (Names){0};
        for (size_t k = 0; k < names.count; k++) {
            const char *path = text("%s/%s", both[i], names.items[k]);
            FileFacts facts;
            if (file_facts(path, &facts)) {
                const SeenFile *known = seen_find(memory, path, &facts);
                PUSH(&out, (SeenFile){facts.size, facts.changed, known ? known->digest : nullptr, known ? known->boot : nullptr, path});
            }
        }
    }
    return out;
}

static bool waits(const Converter *const *wanted, size_t count, const Converter *game)
{
    for (size_t i = 0; i < count; i++) {
        if (wanted[i] == game) {
            return true;
        }
    }
    return false;
}

static bool is_listed(const MoaModsScan *scan, const Converter *game)
{
    for (size_t i = 0; i < scan->count; i++) {
        if (scan->roms[i].id == game->id) {
            return true;
        }
    }
    return false;
}

static void scan_folders(void *context)
{
    const Scan *scan = context;
    const char *user = scan->folders->user;
    const Converter *wanted[MOA_MODS_PACKS];
    size_t count = 0;
    FileFacts facts;
    NEED(file_facts(user, &facts) && facts.folder, "%s is no folder", user);
    NEED(scan->shelf->count <= MOA_MODS_PACKS, "there are too many games");
    for (size_t i = 0; i < scan->shelf->count; i++) {
        const Converter *game = scan->shelf->games[i];
        file_delete(text("%s.new", pack_place(game, game->ending, user))); /* of an install that was cut off */
        if (is_current(scan->shelf, game, user)) {
            scan->out->current++;
        } else {
            wanted[count++] = game;
        }
    }
    if (!count) {
        return;
    }
    const Seen memory = seen_read(user);
    Seen files = list_files(scan->folders, &memory);
    bool fresh = memory.count != files.count;
    scan->report->rows = files.count;
    for (size_t i = 0; i < files.count; i++) {
        SeenFile *file = &files.items[i];
        scan->report->row = i;
        if (!file->digest) {
            const ImageFacts image = image_look(file->path);
            file->digest = image.key;
            file->boot = image.boot ? image.boot : "-";
            fresh = true;
        }
        /* Every edition of a game makes the same pack, so the first one that is found does. */
        const Match match = match_of(scan->shelf, file->digest, file->boot);
        if (match.game && !match.edition->refusal && waits(wanted, count, match.game) && !is_listed(scan->out, match.game) &&
            (!match.release || is_whole(match.game, file->path))) {
            name_rom(&scan->out->roms[scan->out->count++], &match, file->path);
        }
    }
    if (fresh) {
        seen_write(&files, user);
    }
}

static bool are_given(const MoaModsFolders *folders) { return folders && folders->roms && *folders->roms && folders->user && *folders->user; }

MoaModsStatus shelf_scan(const Shelf *shelf, const MoaModsFolders *folders, MoaModsProgressFn progress, void *context, MoaModsScan *out)
{
    if (!are_given(folders) || !out) {
        return MOA_MODS_INVALID;
    }
    *out = (MoaModsScan){0};
    Report report = {.progress = progress, .context = context, .rows = 1};
    Scan scan = {shelf, folders, out, &report};
    const MoaModsStatus status = run(&report, scan_folders, &scan);
    if (status == MOA_MODS_STOPPED || status == MOA_MODS_FAILED) {
        *out = (MoaModsScan){0}; /* a part of a scan is none */
        (void)line_put(out->message, sizeof out->message, "%s", fail_message);
    }
    return status;
}

/* ---- the install ---- */

typedef struct {
    const Shelf *shelf;
    const char *user;
    MoaModsRom *rom;
} Row;

static void install_row(void *context)
{
    const Row *row = context;
    const Converter *game = nullptr;
    for (size_t i = 0; i < row->shelf->count; i++) {
        game = !strcmp(row->shelf->games[i]->id, row->rom->id) ? row->shelf->games[i] : game;
    }
    NEED(game, "no game offers the pack %s", row->rom->id);
    const Bytes archive = row->shelf->build(game, row->rom->path);
    if (row->shelf->ledger) {
        const ZipFiles files = zip_read(archive);
        ledger_take(row->shelf->ledger, game->id, &files);
    }
    const char *path = pack_install(game, archive, row->user);
    NEED(is_current(row->shelf, game, row->user), "%s was written and does not read back: %s", path, text("%s", fail_message));
    NEED(line_put(row->rom->pack_path, sizeof row->rom->pack_path, "%s", path), "the path %s is too long", path);
    row->rom->assets = (uint32_t)zip_count(archive);
    row->rom->bytes = archive.size;
}

MoaModsStatus shelf_install(const Shelf *shelf, const MoaModsFolders *folders, MoaModsScan *scan, MoaModsProgressFn progress, void *context)
{
    if (!are_given(folders) || !scan || scan->count > MOA_MODS_PACKS) {
        return MOA_MODS_INVALID;
    }
    Report report = {.progress = progress, .context = context, .rows = scan->count};
    bool good = true;
    for (size_t i = 0; i < scan->count; i++) {
        MoaModsRom *rom = &scan->roms[i];
        if (rom->state == MOA_MODS_INSTALLED) {
            continue;
        }
        report.rom = rom;
        report.row = i;
        report.read = false;
        rom->message[0] = '\0';
        rom->state = MOA_MODS_PENDING;
        Row row = {shelf, folders->user, rom};
        const MoaModsStatus status = run(&report, install_row, &row);
        if (status == MOA_MODS_BUSY || status == MOA_MODS_STOPPED) {
            return status;
        }
        rom->state = status == MOA_MODS_OK ? MOA_MODS_INSTALLED : MOA_MODS_REFUSED;
        if (status != MOA_MODS_OK) {
            good = false;
            (void)line_put(rom->message, sizeof rom->message, "%s", fail_message);
        }
    }
    return good ? MOA_MODS_OK : MOA_MODS_FAILED;
}

/* ---- the report ---- */

typedef struct {
    const Shelf *shelf;
    const char *user, *path;
} Wanted;

static void count_installed(const Shelf *shelf, const char *pack, const char *user)
{
    const Converter *game = nullptr;
    for (size_t i = 0; i < shelf->count; i++) {
        game = !strcmp(shelf->games[i]->id, pack) ? shelf->games[i] : game;
    }
    NEED(game, "no game offers the pack %s, which the baseline names", pack);
    NEED(is_current(shelf, game, user), "there is no report, for the pack %s is not up to date. Put an image of %s into the ROM folder", pack,
         game->title);
    const MemMark mark = mem_mark();
    const ZipFiles files = zip_read(read_file(pack_place(game, game->ending, user)));
    ledger_take(shelf->ledger, game->id, &files);
    mem_free_since(mark);
    assets_forget(); /* the schemas stood in that memory */
}

static void write_report(void *context)
{
    const Wanted *wanted = context;
    Ledger *ledger = wanted->shelf->ledger;
    const Json *packs = json_get(json_read(ledger->baseline(), "the baseline"), "packs");
    for (size_t i = 0; i < packs->count; i++) {
        if (!ledger_find(ledger, packs->keys[i])) {
            count_installed(wanted->shelf, packs->keys[i], wanted->user);
        }
    }
    write_in_one_step(wanted->path, ledger_report(ledger));
}

MoaModsStatus shelf_report(const Shelf *shelf, const char *user, const char *path, char message[static MOA_MODS_MESSAGE_BYTES])
{
    message[0] = '\0';
    if (!shelf->ledger || !user || !*user || !path || !*path) {
        return MOA_MODS_INVALID;
    }
    Report report = {.rows = 1};
    Wanted wanted = {shelf, user, path};
    const MoaModsStatus status = run(&report, write_report, &wanted);
    if (status == MOA_MODS_FAILED) {
        (void)line_put(message, MOA_MODS_MESSAGE_BYTES, "%s", fail_message);
    }
    return status;
}

/* ---- one file ---- */

typedef struct {
    const Shelf *shelf;
    const char *path;
    MoaModsRom *out;
    MoaModsStatus answer;
} Question;

/* The game that an unknown image is a release of, by the id of its cartridge or the name of its disc. */
static const Converter *kin_of(const Shelf *shelf, const ImageFacts *image)
{
    for (size_t i = 0; i < shelf->count; i++) {
        const Converter *game = shelf->games[i];
        for (size_t k = 0; image->cart && k < game->cart_count; k++) {
            if (!strncmp(image->cart, game->carts[k], strlen(game->carts[k]))) {
                return game;
            }
        }
        if (image->volume && game->volume && !strcmp(image->volume, game->volume)) {
            return game;
        }
    }
    return nullptr;
}

/* The edition whose id and revision an image names without being a good dump of it. */
static const Edition *named_edition(const Converter *game, const ImageFacts *image)
{
    for (size_t i = 0; image->cart && i < game->edition_count; i++) {
        const Edition *edition = &game->editions[i];
        const char *id = strchr(edition->serial, '-');
        if (id && !strncmp(id + 1, image->cart, strlen(image->cart)) && edition->revision == image->revision && !edition->refusal) {
            return edition;
        }
    }
    return nullptr;
}

static void identify(void *context)
{
    Question *question = context;
    FileFacts facts;
    NEED(file_facts(question->path, &facts) && !facts.folder, "there is no file %s", question->path);
    const ImageFacts image = image_look(question->path);
    Match match = match_of(question->shelf, image.key, image.boot);
    const char *why = match.edition ? match.edition->refusal : nullptr;
    question->answer = !match.edition ? MOA_MODS_UNKNOWN : why ? MOA_MODS_UNSUPPORTED : MOA_MODS_OK;
    if (match.release && !is_whole(match.game, question->path)) {
        question->answer = MOA_MODS_DAMAGED;
        why = "the disc lacks files of the game";
    }
    if (!match.game) {
        match.game = kin_of(question->shelf, &image);
        if (!match.game) {
            return;
        }
        match.edition = named_edition(match.game, &image);
        question->answer = match.edition ? MOA_MODS_DAMAGED : MOA_MODS_UNSUPPORTED;
        why = match.edition ? "no good dump of this cartridge" : "this release is not supported"; /* for a list with little room */
        match.edition = match.edition ? match.edition : &match.game->editions[0];
    }
    name_rom(question->out, &match, question->path);
    NEED(!why || line_put(question->out->message, sizeof question->out->message, "%s", why), "a message is too long");
}

MoaModsStatus shelf_identify(const Shelf *shelf, const char *path, MoaModsRom *out)
{
    if (!path || !*path || !out) {
        return MOA_MODS_INVALID;
    }
    *out = (MoaModsRom){0};
    Report report = {.rows = 1};
    Question question = {.shelf = shelf, .path = path, .out = out};
    const MoaModsStatus status = run(&report, identify, &question);
    if (status == MOA_MODS_FAILED) {
        *out = (MoaModsRom){0};
        (void)line_put(out->message, sizeof out->message, "%s", fail_message);
    }
    return status == MOA_MODS_OK ? question.answer : status;
}
