/* How many assets of a cartridge each pack holds, and the gate over those counts.
 *
 * A pack lists every asset of its image itself, in data/<pack>/levels.json, figures.json, pictures.json, shapes.json and sounds.json. An
 * asset is read, or empty in the image, or unread: the image holds bytes for it that the converter did not take. The counts come from
 * those lists alone, so nothing here knows an image, its region or its digest.
 *
 * The baseline is catalogs/asset-counts.json, a report that was kept. A pack with any count below it is refused. A pack that the baseline
 * does not name is not counted. */
#ifndef INSTALL_LEDGER_H
#define INSTALL_LEDGER_H

#include "core/zip.h"
#include "moa_example_mods.h"

typedef enum { ASSET_LEVEL, ASSET_MOVE, ASSET_PICTURE, ASSET_SHAPE, ASSET_SOUND, ASSET_KINDS } AssetKind;
typedef enum { COUNT_READ, COUNT_EMPTY, COUNT_UNREAD, COUNTS } AssetCount;

typedef struct {
    const char *pack;
    int64_t counts[ASSET_KINDS][COUNTS];
} LedgerRow;

typedef struct {
    Bytes (*baseline)(void);
    LedgerRow rows[MOA_MODS_PACKS];
    size_t count;
} Ledger;

/* The baseline of this library. */
[[nodiscard]] Bytes ledger_baseline(void);
/* Whether a build makes a kind. Only one with maps reads levels, so any other one neither reports nor judges them. */
[[nodiscard]] bool ledger_makes(AssetKind kind);
/* The row of a pack, or NULL. */
[[nodiscard]] const LedgerRow *ledger_find(const Ledger *ledger, const char *pack);
/* Counts the files of a finished pack in place of an earlier count of it, and then refuses it with every count that fell. The ledger
 * keeps the pointer to the id. */
void ledger_take(Ledger *ledger, const char *pack, const ZipFiles *files);
/* The rows as a document with sorted keys and no time, path or host, so equal packs give equal bytes. */
[[nodiscard]] Bytes ledger_report(const Ledger *ledger);

#endif
