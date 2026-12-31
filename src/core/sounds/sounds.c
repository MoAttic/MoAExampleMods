#include "core/sounds/sounds.h"

/* The number that the list gives the drum set. Instruments count from 0. */
enum { DRUMS = -1 };

/* Writes the sound of one record of a bank, if it has samples, and answers its row. */
static Json *add_sound(Pack *pack, const Bank *bank, uint32_t pointer, int64_t number, const char *path)
{
    Json *row = JSON_NEW({"number", json_int(number)});
    size_t wave_table = bank_at(bank, be32(bank->data, bank_at(bank, pointer) + 8));
    if (!be32(bank->data, wave_table + 4)) {
        json_set(row, "empty", json_bool(true));
        return row;
    }
    Sound sound = bank_wave(bank, wave_table);
    pack_add_from(pack, path, bank_wav(bank, &sound),
                  SOURCE_SPAN(pack->source, sound.start, sound.start + sound.length, {"index", number}));
    json_set(row, "path", json_text(path));
    if (sound.loops) {
        json_set(row, "loop_start", json_int(sound.loop_start));
        json_set(row, "loop_end", json_int(sound.loop_end));
        json_set(row, "repeats", json_int(sound.repeats));
    }
    return row;
}

static Json *effects_of(Pack *pack, const Bank *bank)
{
    Json *rows = json_list();
    for (size_t i = 0; i < bank->sound_count; i++) {
        json_push(rows, add_sound(pack, bank, bank->sounds[i], (int64_t)i, text("audio/%s/sfx/%04zu.wav", pack->id, i)));
    }
    return rows;
}

/* A bank names its drum set first and then its instruments. A pointer of 0 is a place without one. */
static Json *instruments_of(Pack *pack, const Bank *bank)
{
    Json *rows = json_list();
    for (size_t place = 0; place <= bank->instruments; place++) {
        uint32_t pointer = be32(bank->data, bank->bank + 8 + 4 * place);
        if (!pointer) {
            continue;
        }
        int instrument = place ? (int)place - 1 : DRUMS;
        const char *name = place ? text("%03d", instrument) : "drums";
        size_t head = bank_at(bank, pointer), count = be16(bank->data, head + 14);
        for (size_t i = 0; i < count; i++) {
            const char *path = text("audio/%s/instruments/%s-%03zu.wav", pack->id, name, i);
            Json *row = add_sound(pack, bank, be32(bank->data, head + 16 + 4 * i), (int64_t)i, path);
            json_set(row, "instrument", json_int(instrument));
            json_push(rows, row);
        }
    }
    return rows;
}

static Json *control_of(const Pack *pack, const Bank *bank)
{
    return source_span_of(pack->source, bank->control, bank->bank + 12 + 4 * bank->instruments, nullptr, 0);
}

void sounds_export(Pack *pack, BankPlace effects, BankPlace instruments)
{
    Bank sfx = bank_open_effects(pack->source, effects), music = bank_open(pack->source, instruments);
    Json *list = JSON_NEW({"schema", json_text("modinstaller.sounds/1")}, {"rate", json_int(SYNTH_RATE)},
                          {"effects", effects_of(pack, &sfx)}, {"instruments", instruments_of(pack, &music)});
    Json *sources = json_list();
    json_push(sources, control_of(pack, &sfx));
    json_push(sources, control_of(pack, &music));
    pack_add(pack, text("data/%s/sounds.json", pack->id), json_write(list, false), sources);
}
