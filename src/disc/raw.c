/* An image that holds its sectors one after another: an ISO with the 2048 bytes of each, or the BIN of a CUE sheet with the 2352 bytes that
 * lie on a disc, of which the 2048 follow a head. */
#include "disc/disc.h"

enum { EACH = 128, LABEL = 16, MARK = 5 };

typedef struct {
    size_t stride, skip;
} RawForm;
static const RawForm FORMS[] = {{DISC_SECTOR, 0}, {2352, 16}, {2352, 24}};

/* The form in which sector 16 describes a volume, or NULL. */
static const RawForm *form_of(Store *store)
{
    for (size_t i = 0; i < COUNT(FORMS); i++) {
        uint8_t mark[MARK];
        if (store_size(store) < (LABEL + 1) * FORMS[i].stride) {
            continue;
        }
        store_read(store, LABEL * FORMS[i].stride + FORMS[i].skip + 1, mark, MARK);
        if (!memcmp(mark, "CD001", MARK)) {
            return &FORMS[i];
        }
    }
    return nullptr;
}

static bool fits(Store *store) { return form_of(store) != nullptr; }

typedef struct {
    const RawForm *form;
    uint8_t *block; /* as the image holds it */
} Raw;

static void open_raw(Disc *disc)
{
    Raw *raw = mem(1, sizeof *raw);
    raw->form = form_of(disc->store);
    raw->block = mem(EACH, raw->form->stride);
    disc->state = raw;
    disc->sectors = (size_t)(store_size(disc->store) / raw->form->stride);
    disc->each = EACH;
}

static void read_raw(Disc *disc, size_t number, uint8_t *out)
{
    const Raw *raw = disc->state;
    const size_t stride = raw->form->stride, first = number * EACH, left = disc->sectors - first, count = left < EACH ? left : EACH;
    store_read(disc->store, (uint64_t)first * stride, raw->block, count * stride);
    for (size_t i = 0; i < count; i++) {
        memcpy(out + i * DISC_SECTOR, raw->block + i * stride + raw->form->skip, DISC_SECTOR);
    }
}

/* Takes the sectors out of the parts of a store, which end anywhere. */
typedef struct {
    const RawForm *form;
    uint64_t at;
    void (*take)(void *context, Bytes sectors);
    void *context;
} Cutter;

static void cut_part(void *context, Bytes part)
{
    Cutter *cutter = context;
    const size_t stride = cutter->form->stride, first = cutter->form->skip, last = first + DISC_SECTOR;
    for (size_t at = 0; at < part.size;) {
        const size_t inside = (size_t)(cutter->at % stride), goal = inside < first ? first : inside < last ? last : stride;
        const size_t left = part.size - at, size = goal - inside < left ? goal - inside : left;
        if (inside >= first && inside < last) {
            cutter->take(cutter->context, cut(part, at, at + size));
        }
        at += size;
        cutter->at += size;
    }
}

static void prove_raw(Disc *disc, void (*take)(void *context, Bytes sectors), void *context)
{
    const Raw *raw = disc->state;
    if (raw->form->stride == DISC_SECTOR) {
        store_give(disc->store, take, context);
        return;
    }
    Cutter cutter = {.form = raw->form, .take = take, .context = context};
    store_give(disc->store, cut_part, &cutter);
}

const DiscFormat disc_raw = {.fits = fits, .open = open_raw, .block = read_raw, .prove = prove_raw};
