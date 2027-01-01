#include "install/ledger.h"

#include "core/assets.h"
#include "core/schema.h"

static const char SCHEMA[] = "modinstaller.asset-counts/1", BASELINE[] = "catalogs/asset-counts.json";
static const char *const NAMES[COUNTS] = {"read", "empty", "unread"};

/* The list of each kind and its fields for the three counts. NULL stands for a count that its list cannot have: no reader calls a level
 * empty, and a picture or a shape that does not read refuses the pack. */
static const struct {
    const char *kind, *list, *fields[COUNTS];
} KINDS[ASSET_KINDS] = {
    [ASSET_LEVEL] = {"level", "levels", {"arenas", nullptr, "refused"}},
    [ASSET_MOVE] = {"move", "figures", {"moves", "empty", "unread"}},
    [ASSET_PICTURE] = {"picture", "pictures", {"written", "empty", nullptr}},
    [ASSET_SHAPE] = {"shape", "shapes", {"written", "empty", nullptr}},
    [ASSET_SOUND] = {"sound", "sounds", {nullptr, nullptr, nullptr}}, /* its rows are counted */
};

Bytes ledger_baseline(void) { return asset(BASELINE); }

bool ledger_makes(AssetKind kind) { return kind != ASSET_LEVEL || MODINSTALLER_MAPS; }

const LedgerRow *ledger_find(const Ledger *ledger, const char *pack)
{
    for (size_t i = 0; i < ledger->count; i++) {
        if (!strcmp(ledger->rows[i].pack, pack)) {
            return &ledger->rows[i];
        }
    }
    return nullptr;
}

static const Json *list_of(const char *pack, const char *list, const ZipFiles *files)
{
    const char *path = text("data/%s/%s.json", pack, list);
    for (size_t i = 0; i < files->count; i++) {
        if (!strcmp(files->items[i].name, path)) {
            return json_read(files->items[i].data, path);
        }
    }
    fail("the pack %s holds no %s to count", pack, path);
}

static void count_sounds(const Json *rows, int64_t *counts)
{
    for (size_t i = 0; i < rows->count; i++) {
        counts[json_find(rows->items[i], "empty") ? COUNT_EMPTY : COUNT_READ]++;
    }
}

static LedgerRow row_of(const char *pack, const ZipFiles *files)
{
    LedgerRow out = {.pack = pack};
    for (size_t kind = 0; kind < ASSET_KINDS; kind++) {
        if (!ledger_makes((AssetKind)kind)) {
            continue;
        }
        const Json *list = list_of(pack, KINDS[kind].list, files);
        for (size_t c = 0; c < COUNTS; c++) {
            const char *field = KINDS[kind].fields[c];
            out.counts[kind][c] = field ? json_get_int(list, field) : 0;
        }
        if (kind == ASSET_SOUND) {
            count_sounds(json_get(list, "effects"), out.counts[kind]);
            count_sounds(json_get(list, "instruments"), out.counts[kind]);
        }
    }
    return out;
}

static void judge(const LedgerRow *row, const Json *kept)
{
    const char *fallen = "";
    for (size_t kind = 0; kind < ASSET_KINDS; kind++) {
        if (!ledger_makes((AssetKind)kind)) {
            continue;
        }
        const Json *least = json_get(kept, KINDS[kind].kind);
        for (size_t c = 0; c < COUNTS; c++) {
            const int64_t before = json_get_int(least, NAMES[c]), now = row->counts[kind][c];
            if (now < before) {
                fallen = text("%s %s %s fell from %lld to %lld.", fallen, KINDS[kind].kind, NAMES[c], (long long)before, (long long)now);
            }
        }
    }
    NEED(!*fallen, "the assets of %s fell below %s:%s", row->pack, BASELINE, fallen);
}

void ledger_take(Ledger *ledger, const char *pack, const ZipFiles *files)
{
    const Json *baseline = json_read(ledger->baseline(), BASELINE);
    schema_check(baseline, schema_load(SCHEMA), BASELINE);
    const Json *kept = json_find(json_get(baseline, "packs"), pack);
    if (!kept) {
        return;
    }
    const LedgerRow row = row_of(pack, files);
    size_t at = 0;
    while (at < ledger->count && strcmp(ledger->rows[at].pack, pack) != 0) {
        at++;
    }
    NEED(at < COUNT(ledger->rows), "there are too many packs to count");
    ledger->rows[at] = row;
    ledger->count += at == ledger->count;
    judge(&row, kept);
}

Bytes ledger_report(const Ledger *ledger)
{
    Json *packs = json_object_of(nullptr, 0);
    for (size_t i = 0; i < ledger->count; i++) {
        Json *kinds = json_object_of(nullptr, 0);
        for (size_t kind = 0; kind < ASSET_KINDS; kind++) {
            if (!ledger_makes((AssetKind)kind)) {
                continue;
            }
            Json *counts = json_object_of(nullptr, 0);
            for (size_t c = 0; c < COUNTS; c++) {
                json_set(counts, NAMES[c], json_int(ledger->rows[i].counts[kind][c]));
            }
            json_set(kinds, KINDS[kind].kind, counts);
        }
        json_set(packs, ledger->rows[i].pack, kinds);
    }
    const Json *report = JSON_NEW({"schema", json_text(SCHEMA)}, {"packs", packs});
    schema_check(report, schema_load(SCHEMA), "the report");
    return json_write(report, false);
}
