/* The counts of the assets of a pack, their report and the gate over them. Every pack here is made. */
#include "core/assets.h"
#include "core/json.h"
#include "core/schema.h"
#include "install/ledger.h"
#include "test.h"

/* What a made pack holds. */
typedef struct {
    int levels, refused, moves, unread, pictures, shapes, sounds;
} Made;

static const Made WHOLE = {.levels = 3, .refused = 1, .moves = 5, .unread = 2, .pictures = 7, .shapes = 9, .sounds = 2};

static const char BASELINE[] =
    "{\"schema\": \"modinstaller.asset-counts/1\", \"packs\": {\"one\": {\"level\": {\"read\": 3, \"empty\": 0, \"unread\": 1}, "
    "\"move\": {\"read\": 5, \"empty\": 1, \"unread\": 2}, \"picture\": {\"read\": 7, \"empty\": 1, \"unread\": 0}, "
    "\"shape\": {\"read\": 9, \"empty\": 1, \"unread\": 0}, \"sound\": {\"read\": 2, \"empty\": 2, \"unread\": 0}}}}";
static Bytes made_baseline(void) { return bytes_text(BASELINE); }

static ZipFiles made_files(const char *pack, Made made)
{
    const char *sounds = "";
    for (int i = 0; i < made.sounds; i++) {
        sounds = text("%s{\"number\": %d, \"path\": \"audio/one/sfx/a.wav\"}, ", sounds, i);
    }
    ZipFiles out = {0};
    PUSH(&out, (ZipFile){text("data/%s/levels.json", pack), bytes_text(text("{\"arenas\": %d, \"refused\": %d}", made.levels, made.refused))});
    PUSH(&out, (ZipFile){text("data/%s/figures.json", pack),
                         bytes_text(text("{\"moves\": %d, \"empty\": 1, \"unread\": %d}", made.moves, made.unread))});
    PUSH(&out, (ZipFile){text("data/%s/pictures.json", pack), bytes_text(text("{\"written\": %d, \"empty\": 1}", made.pictures))});
    PUSH(&out, (ZipFile){text("data/%s/shapes.json", pack), bytes_text(text("{\"written\": %d, \"empty\": 1}", made.shapes))});
    PUSH(&out, (ZipFile){text("data/%s/sounds.json", pack),
                         bytes_text(text("{\"effects\": [%s{\"number\": 9, \"empty\": true}], "
                                         "\"instruments\": [{\"instrument\": -1, \"number\": 0, \"empty\": true}]}",
                                         sounds))});
    return out;
}

static void take(Ledger *ledger, const char *pack, Made made)
{
    const ZipFiles files = made_files(pack, made);
    ledger_take(ledger, pack, &files);
}

static void a_pack_is_counted_from_its_own_lists(void)
{
    Ledger ledger = {.baseline = made_baseline};
    take(&ledger, "one", WHOLE);
    take(&ledger, "one", WHOLE); /* again, in its place */
    CHECK(ledger.count == 1 && ledger_find(&ledger, "one") && !ledger_find(&ledger, "two"));
    const LedgerRow *row = ledger_find(&ledger, "one");
    CHECK(row->counts[ASSET_MOVE][COUNT_READ] == 5 && row->counts[ASSET_MOVE][COUNT_EMPTY] == 1 && row->counts[ASSET_MOVE][COUNT_UNREAD] == 2);
    CHECK(row->counts[ASSET_SOUND][COUNT_READ] == 2 && row->counts[ASSET_SOUND][COUNT_EMPTY] == 2);
    CHECK(row->counts[ASSET_LEVEL][COUNT_READ] == (ledger_makes(ASSET_LEVEL) ? 3 : 0));
}

static void a_pack_that_the_baseline_does_not_name_is_not_counted(void)
{
    Ledger ledger = {.baseline = made_baseline};
    const ZipFiles none = {0};
    ledger_take(&ledger, "other", &none);
    CHECK(!ledger.count);
    REFUSED("holds no data/one/", ledger_take(&ledger, "one", &none));
}

static void the_gate_names_every_count_that_fell(void)
{
    Ledger ledger = {.baseline = made_baseline};
    Made made = WHOLE;
    made.pictures++; /* more is fine */
    take(&ledger, "one", made);
    made = WHOLE;
    made.shapes--;
    REFUSED("shape read fell from 9 to 8", take(&ledger, "one", made));
    made.sounds = 0;
    REFUSED("shape read fell from 9 to 8. sound read fell from 2 to 0", take(&ledger, "one", made));
    CHECK(ledger_find(&ledger, "one")->counts[ASSET_SOUND][COUNT_READ] == 0); /* the report shows what was refused */
    made = WHOLE;
    made.unread = 0;
    REFUSED("move unread fell from 2 to 0", take(&ledger, "one", made));
    made = WHOLE;
    made.levels = 0;
    if (ledger_makes(ASSET_LEVEL)) {
        REFUSED("level read fell from 3 to 0", take(&ledger, "one", made));
    } else {
        take(&ledger, "one", made);
    }
}

static void equal_packs_give_an_equal_report_that_is_a_baseline(void)
{
    Ledger ledger = {.baseline = made_baseline}, again = {.baseline = made_baseline};
    take(&ledger, "one", WHOLE);
    take(&again, "one", WHOLE);
    const Bytes report = ledger_report(&ledger);
    CHECK(same_bytes(report, ledger_report(&again)));
    const Json *read = json_read(report, "the report"), *kept = json_read(made_baseline(), "the baseline");
    const Json *now = json_get(json_get(read, "packs"), "one"), *before = json_get(json_get(kept, "packs"), "one");
    CHECK(now->count == (ledger_makes(ASSET_LEVEL) ? ASSET_KINDS : ASSET_KINDS - 1));
    for (size_t i = 0; i < now->count; i++) {
        CHECK(json_equal(now->items[i], json_get(before, now->keys[i])));
    }
}

static Bytes old_baseline(void) { return bytes_text("{\"schema\": \"motech.report/1\", \"packs\": {}}"); }

static void a_baseline_of_another_form_is_refused(void)
{
    Ledger ledger = {.baseline = old_baseline};
    REFUSED("schema: the value is not allowed", take(&ledger, "one", WHOLE));
}

static void the_library_keeps_a_baseline_for_the_three_cartridges(void)
{
    static const char *const packs[] = {"turok1", "turok2", "turok3"}, *const kinds[] = {"level", "move", "picture", "shape", "sound"};
    const Json *kept = json_read(ledger_baseline(), "the baseline");
    schema_check(kept, schema_load("modinstaller.asset-counts/1"), "the baseline");
    CHECK(json_get(kept, "packs")->count == COUNT(packs));
    for (size_t i = 0; i < COUNT(packs); i++) {
        for (size_t k = 0; k < COUNT(kinds); k++) {
            CHECK(json_get_int(json_get(json_get(json_get(kept, "packs"), packs[i]), kinds[k]), "read") > 0);
        }
    }
}

#define TEST(name) {#name, name}
TestList ledger_tests(void)
{
    static const Test tests[] = {TEST(a_pack_is_counted_from_its_own_lists), TEST(a_pack_that_the_baseline_does_not_name_is_not_counted),
                                 TEST(the_gate_names_every_count_that_fell), TEST(equal_packs_give_an_equal_report_that_is_a_baseline),
                                 TEST(a_baseline_of_another_form_is_refused), TEST(the_library_keeps_a_baseline_for_the_three_cartridges)};
    return (TestList){tests, COUNT(tests)};
}
