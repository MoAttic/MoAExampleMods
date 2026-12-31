/* The sound banks of the disc.
 *
 * BANKLKUP.DAT gives each bank its pak, offset and data size, and PAKFILES.DAT the names of the paks. A bank is a header of up to 400 sounds
 * (offset, loop, rate) and then ADPCM data. A catalog names a sound of the bank set sfx by bank * 1000 + sound, counted from 0. Each pak
 * ships twice and the first copy is read. */
#include "games/gtasa/gtasa.h"

#include "core/normalization.h"
#include "ps2/ps2.h"

enum { HEADER = 4804, SLOTS = 400, PAK_NAME = 52, BANK_ROW = 12, SOUNDS = 1000 };

CueSounds gtasa_cue(Pack *pack, int64_t number)
{
    Disc *disc = pack->source->disc;
    Bytes paks = disc_read_file(disc, "AUDIO/CONFIG/PAKFILES.DAT"), banks = disc_read_file(disc, "AUDIO/CONFIG/BANKLKUP.DAT");
    size_t bank = (size_t)(number / SOUNDS), slot = (size_t)(number % SOUNDS);
    NEED(number >= 0 && banks.size % BANK_ROW == 0 && bank < banks.size / BANK_ROW, "the disc has no sound bank %zu", bank);
    size_t pak = u8(banks, BANK_ROW * bank), offset = le32(banks, BANK_ROW * bank + 4), size = le32(banks, BANK_ROW * bank + 8);
    Bytes name = cut(paks, PAK_NAME * pak, PAK_NAME * (pak + 1));
    const char *path = text("AUDIO/SFX/%.*s01.PAK", PAK_NAME, (const char *)name.data);
    Bytes head = disc_read(disc, path, offset, offset + HEADER);
    size_t count = le16(head, 0), row = 4 + BANK_ROW * slot;
    NEED(count <= SLOTS && slot < count, "bank %zu has %zu sounds and no sound %zu", bank, count, slot);
    size_t start = le32(head, row), end = slot + 1 < count ? le32(head, row + BANK_ROW) : size;
    unsigned rate = le16(head, row + 8);
    NEED(rate && start < end && end <= size, "sound %zu of bank %zu has a range or rate that does not fit its bank", slot, bank);
    size_t first = offset + HEADER + start;
    Bytes data = disc_read(disc, path, first, first + end - start);
    SpuSound sound = spu_decode(data);
    CueSounds out = {0};
    if (!sound.count) {
        return out;
    }
    double *samples = mem(sound.count, sizeof *samples);
    for (size_t i = 0; i < sound.count; i++) {
        samples[i] = sound.samples[i];
    }
    Json *sources = json_list();
    json_push(sources, disc_row(path, text("bank%zu/%zu", bank, slot), first, data));
    PUSH(&out, (CueSound){.name = text("%04lld", (long long)number), .samples = samples, .count = sound.count, .rate = rate,
                          .sources = sources, .falloff = normalization_falloff(normalization(), "gtasa"), .loops = sound.loops,
                          .loop_start = (int64_t)sound.loop_start,
                          .loop_end = (int64_t)sound.count});
    return out;
}
