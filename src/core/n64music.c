#include "core/n64music.h"

#include <stdlib.h>

#include "core/number.h"

enum {
    TRACKS = 16,
    HEAD = 68,           /* a sequence starts with 16 track offsets and the ticks of a quarter note */
    COPY = 0xFE,         /* the byte that starts a run of earlier bytes */
    LOOP_START = 0x2E,
    LOOP_END = 0x2D,
    FOREVER = 0xFF,      /* the count of a loop that the player never leaves, so nothing after its end is played */
    PERCUSSION = 0xFFFF, /* the instrument number of the drum set */
    BANK_VERSION = 3,
    DRUMS = 9,
    SILENT = 0xFF,       /* the song byte of a region that names none */
    PLAIN_BEND = 200,
};
static const char MARK[] = "MWSQ"; /* the mark of a loop, which the player of the game follows inside a track */

/* The bytes of one track as the player of the cartridge reads them, with the copied runs filled in. */
typedef struct {
    Bytes data;
    size_t at, end, copy, left;
} Reader;

typedef struct {
    uint32_t tick;
    int rank;     /* sorts the end of a note before what starts there */
    size_t order; /* keeps events of one tick as they came */
    Bytes data;   /* of the MIDI file, without its time */
} Event;

typedef struct {
    Event *items;
    size_t count, room;
} Events;

static unsigned next_raw(Reader *r)
{
    NEED(r->at < r->end, "a track of a song ends inside an event");
    return r->data.data[r->at++];
}

static unsigned next_byte(Reader *r)
{
    if (!r->left) {
        size_t marker = r->at;
        unsigned value = next_raw(r);
        if (value != COPY) {
            return value;
        }
        unsigned high = next_raw(r);
        if (high == COPY) {
            return COPY;
        }
        size_t distance = (size_t)high << 8 | next_raw(r);
        r->left = next_raw(r);
        NEED(distance + HEAD <= marker && r->left && r->left <= distance, "a track of a song copies bytes that it does not have");
        r->copy = marker - distance;
    }
    r->left--;
    return r->data.data[r->copy++];
}

static uint32_t next_number(Reader *r)
{
    uint32_t value = 0;
    for (int i = 0; i < 4; i++) {
        unsigned byte = next_byte(r);
        value = value << 7 | (byte & 127);
        if (byte < 128) {
            return value;
        }
    }
    fail("a track of a song holds a number of more than four bytes");
}

static unsigned next_low(Reader *r)
{
    unsigned value = next_byte(r);
    NEED(value < 128, "a track of a song holds an event with a wrong byte");
    return value;
}

static void put_quantity(Buffer *out, uint32_t value)
{
    int more = 0;
    while (value >> (7 * (more + 1))) {
        more++;
    }
    for (; more; more--) {
        put_u8(out, (value >> (7 * more) & 127) | 128);
    }
    put_u8(out, value & 127);
}

/* The events of a track in the order of the source, with the byte where each starts, or 0 inside a copied run. */
typedef struct {
    Events events;
    struct {
        size_t *items;
        size_t count, room;
    } places;
} TrackEvents;

/* The mark that sends a track back to the event at a byte: its tick and its place among those of that tick. */
static void put_loop(Buffer *out, const TrackEvents *track, size_t target, unsigned count, unsigned again)
{
    size_t first = 0;
    while (first < track->places.count && track->places.items[first] != target) {
        first++;
    }
    NEED(target && first < track->places.count, "a loop of a song starts inside an event");
    uint32_t tick = track->events.items[first].tick;
    unsigned skip = 0;
    while (skip < first && track->events.items[first - skip - 1].tick == tick) {
        skip++;
    }
    NEED(skip < 256, "a loop of a song starts behind too many events");
    put(out, "\xff\x7f\x0c", 3);
    put_text(out, MARK);
    put_u8(out, LOOP_END);
    put_u8(out, count);
    put_u8(out, again);
    put_be32(out, tick);
    put_u8(out, skip);
}

/* The mark of the place that a loop starts at. The player gives it nothing to do and counts it as an event. */
static void put_start(Buffer *out)
{
    put(out, "\xff\x7f\x06", 3);
    put_text(out, MARK);
    put_u8(out, LOOP_START);
    put_u8(out, 0);
}

static void add_event(TrackEvents *track, uint32_t tick, Buffer made, size_t place)
{
    PUSH(&track->events, (Event){tick, 1, track->events.count, bytes_of(&made)});
    PUSH(&track->places, place);
}

/* A meta event that starts at the byte place. False at the end of the track. */
static bool read_meta(Reader *r, TrackEvents *track, uint32_t tick, size_t place, Buffer *out, bool *last)
{
    unsigned kind = next_byte(r);
    if (kind == 0x2F) {
        return false;
    }
    if (kind == 0x51) {
        put(out, "\xff\x51\x03", 3);
        for (int i = 0; i < 3; i++) {
            put_u8(out, next_byte(r));
        }
    } else if (kind == LOOP_START) { /* its number is no use to a player */
        (void)next_byte(r);
        NEED(next_byte(r) == 0xFF, "a loop of a song has no start");
        put_start(out);
    } else {
        NEED(kind == LOOP_END && !r->left, "a track of a song holds the unknown event %#x", kind);
        unsigned count = next_raw(r), again = next_raw(r);
        size_t back = 0;
        for (int i = 0; i < 4; i++) {
            back = back << 8 | next_raw(r);
        }
        NEED(back <= r->at, "a loop of a song starts before it");
        /* A loop may go back to the delta time of its own end, and then holds nothing but that rest. The player only goes back
         * to an earlier event, so one that does nothing takes the rest, and the end follows it at once. */
        if (place && r->at - back == place) {
            Buffer start = {0};
            put_start(&start);
            add_event(track, tick, start, place);
        }
        put_loop(out, track, r->at - back, count, again);
        *last = count == FOREVER;
    }
    return true;
}

static int by_time(const void *a, const void *b)
{
    const Event *x = a, *y = b;
    if (x->tick != y->tick) {
        return x->tick < y->tick ? -1 : 1;
    }
    return x->rank != y->rank ? x->rank - y->rank : (x->order > y->order) - (x->order < y->order);
}

/* One track as MIDI events with their tick. */
static Events read_track(Bytes data, size_t start, size_t end)
{
    Reader r = {.data = data, .at = start, .end = end};
    TrackEvents track = {0};
    Events ends = {0};
    uint32_t tick = 0;
    unsigned status = 0;
    while (true) {
        size_t place = r.left ? 0 : r.at;
        tick += next_number(&r);
        unsigned first = next_byte(&r);
        Buffer made = {0};
        bool last = false;
        if (first == 0xFF) {
            status = 0;
            if (!read_meta(&r, &track, tick, place, &made, &last)) {
                break;
            }
        } else {
            if (first >= 0x80 && first < 0xF0) {
                status = first;
                first = next_low(&r);
            }
            NEED(status && first < 128, "a track of a song holds an event with no kind");
            put_u8(&made, status);
            put_u8(&made, first);
            if (status >> 4 != 0xC && status >> 4 != 0xD) {
                put_u8(&made, next_low(&r));
            }
            if (status >> 4 == 9) {
                Buffer stop = {0};
                put_u8(&stop, 0x80 | (status & 15));
                put_u8(&stop, first);
                put_u8(&stop, 64);
                PUSH(&ends, (Event){tick + next_number(&r), 0, ends.count, bytes_of(&stop)});
            }
        }
        add_event(&track, tick, made, place);
        if (last) {
            break;
        }
    }
    for (size_t i = 0; i < ends.count; i++) {
        PUSH(&track.events, ends.items[i]);
    }
    if (track.events.count) {
        qsort(track.events.items, track.events.count, sizeof *track.events.items, by_time);
    }
    return track.events;
}

typedef struct {
    unsigned division;
    Events tracks[TRACKS];
    size_t count;
} Sequence;

static Sequence read_sequence(Bytes data)
{
    NEED(data.size >= HEAD, "the bytes are too short for a song");
    Sequence out = {.division = be32(data, 4 * TRACKS)};
    NEED(out.division > 0 && out.division < 0x8000, "the bytes are no compact song");
    for (size_t i = 0; i < TRACKS; i++) {
        size_t start = be32(data, 4 * i), end = data.size;
        if (!start) {
            continue;
        }
        NEED(start >= HEAD && start < data.size, "the bytes are no compact song");
        for (size_t k = 0; k < TRACKS; k++) {
            size_t other = be32(data, 4 * k);
            end = other > start && other < end ? other : end;
        }
        out.tracks[out.count++] = read_track(data, start, end);
    }
    NEED(out.count, "the bytes are no compact song");
    return out;
}

Bytes midi_of(Bytes sequence)
{
    Sequence song = read_sequence(sequence);
    Buffer out = {0};
    put_text(&out, "MThd");
    put_be32(&out, 6);
    put_be16(&out, 1);
    put_be16(&out, (unsigned)song.count);
    put_be16(&out, song.division);
    for (size_t i = 0; i < song.count; i++) {
        Buffer body = {0};
        uint32_t last = 0;
        for (size_t k = 0; k < song.tracks[i].count; k++) {
            const Event *event = &song.tracks[i].items[k];
            put_quantity(&body, event->tick - last);
            put_bytes(&body, event->data);
            last = event->tick;
        }
        put(&body, "\0\xff\x2f\0", 4);
        put_text(&out, "MTrk");
        put_be32(&out, (uint32_t)body.size);
        put_bytes(&out, bytes_of(&body));
    }
    return bytes_of(&out);
}

/* The number of an instrument of the bank, which a control file names in the order drums, 0, 1 and so on. */
static uint32_t instrument_pointer(const Bank *bank, int number)
{
    size_t place = number == PERCUSSION ? 0 : 1 + (size_t)number;
    return place <= bank->instruments ? be32(bank->data, bank->bank + 8 + 4 * place) : 0;
}

/* Adds the instruments that sound in a song. A channel starts on program 0, and the drum channel plays the drum set of a bank
 * that has one. */
static void add_instruments(const Bank *bank, Bytes data, Ints *out)
{
    Sequence song = read_sequence(data);
    Events all = {0};
    for (size_t i = 0; i < song.count; i++) {
        for (size_t k = 0; k < song.tracks[i].count; k++) {
            Event event = song.tracks[i].items[k];
            event.order = all.count;
            PUSH(&all, event);
        }
    }
    if (all.count) {
        qsort(all.items, all.count, sizeof *all.items, by_time);
    }
    int program[16] = {0};
    for (size_t i = 0; i < all.count; i++) {
        const uint8_t *event = all.items[i].data.data;
        int channel = event[0] & 15;
        if (event[0] >> 4 == 0xC) {
            program[channel] = event[1];
        } else if (event[0] >> 4 == 9 && event[2]) {
            int number = channel == DRUMS && instrument_pointer(bank, PERCUSSION) ? PERCUSSION : program[channel];
            if (instrument_pointer(bank, number)) {
                PUSH(out, number);
            }
        }
    }
}

/* Writes the sound records of an instrument in the form that the game reads, and collects their wave tables. */
static size_t put_records(Buffer *out, const Bank *bank, int number, Ints *waves)
{
    Bytes data = bank->data;
    size_t head = bank_at(bank, instrument_pointer(bank, number)), count = be16(data, head + 14);
    int bend = be16s(data, head + 12);
    for (size_t i = 0; i < count; i++) {
        size_t record = bank_at(bank, be32(data, head + 16 + 4 * i));
        size_t envelope = bank_at(bank, be32(data, record)), keys = bank_at(bank, be32(data, record + 4));
        size_t wave_table = bank_at(bank, be32(data, record + 8));
        Sound sound = bank_wave(bank, wave_table);
        put_le32(out, (uint32_t)number);
        put_le32(out, (uint32_t)(sound.start - bank->samples));
        put_bytes(out, cut(data, keys, keys + 6));
        put_bytes(out, cut(data, record + 12, record + 14));
        for (size_t k = 0; k < 3; k++) {
            put_le32(out, be32(data, envelope + 4 * k));
        }
        put_bytes(out, cut(data, envelope + 12, envelope + 14));
        put_le16(out, 0);
        put_le32(out, sound.loop_start);
        put_le32(out, sound.loop_end);
        put_le32(out, sound.repeats);
        put_bytes(out, cut(data, head, head + 2));
        put_le16(out, (unsigned)(bend > 0 ? bend : PLAIN_BEND));
        PUSH(waves, (int)wave_table);
    }
    return count;
}

static void add_bank(Pack *pack, const Bank *bank, const Ints *instruments)
{
    Buffer records = {0}, out = {0};
    Ints waves = {0};
    size_t count = 0;
    for (size_t i = 0; i < instruments->count; i++) {
        count += put_records(&records, bank, instruments->items[i], &waves);
    }
    put_text(&out, "MWIB");
    put_le32(&out, BANK_VERSION);
    put_le32(&out, (uint32_t)bank->instruments);
    put_le32(&out, (uint32_t)count);
    put_bytes(&out, bytes_of(&records));
    pack_add_from(pack, text("data/%s/music.bin", pack->id), bytes_of(&out),
                  source_span_of(pack->source, bank->control, bank->bank + 12 + 4 * bank->instruments, nullptr, 0));
    ints_unique(&waves);
    for (size_t i = 0; i < waves.count; i++) {
        Sound sound = bank_wave(bank, (size_t)waves.items[i]);
        const char *path = text("audio/%s/music/%08zx.wav", pack->id, sound.start - bank->samples);
        if (!pack_find(pack, path)) { /* two wave tables may share their samples */
            pack_add_from(pack, path, bank_wav(bank, &sound),
                          source_span_of(pack->source, sound.start, sound.start + sound.length, nullptr, 0));
        }
    }
}

Songs table_songs(const Source *source, size_t start)
{
    /* The header holds the volume in percent and, as the upper half of a float, the seconds of the fade. */
    Spans top = spans(source->data, source_place(source, start));
    NEED(top.count == 2, "%#zx holds no sound data file", start);
    Spans parts = spans(source->data, top.items[1].start);
    NEED(parts.count == 2, "%#zx holds no songs", start);
    BytesList numbers = rows(cut(source->data, parts.items[0].start, parts.items[0].end), 4);
    Spans found = spans(source->data, parts.items[1].start);
    NEED(found.count == 2 * numbers.count, "the song numbers and the songs do not match");
    Songs out = {0};
    for (size_t i = 0; i < numbers.count; i++) {
        Span head = found.items[2 * i], sequence = found.items[2 * i + 1];
        if (be32(source->data, sequence.start) != HEAD) {
            continue; /* speech, which is packed in a form of its own */
        }
        double seconds = be_half(source->data, head.start + 4);
        int number = (int)be32(numbers.items[i], 0);
        NEED(be32(source->data, head.start) <= 100 && seconds >= 0 && seconds <= 600, "the song %d has no volume or no fade",
             number);
        PUSH(&out, (Song){number, cut(source->data, sequence.start, sequence.end), (int)whole(1000 * seconds),
                          SOURCE_SPAN(source, head.start, sequence.end, {"index", number})});
    }
    return out;
}

/* The song of a level: the one that most of its regions name, the lowest of those that tie. */
static int level_song(const Source *source, const Layout *layout, size_t archive, size_t at)
{
    Spans bank = layout_bank(layout, source, "levels");
    Span found = span_at(&bank, archive, "level");
    BytesList parts = members(cut(source->data, found.start, found.end));
    BytesList walked = members(member(&parts, 1));
    Bytes raw = plain(member(&walked, 0));
    size_t stride = be32(raw, 0), count = be32(raw, 4), names[256] = {0};
    NEED(at < stride && 8 + stride * count <= raw.size, "level %zu of %s holds no regions", archive, layout->pack);
    for (size_t i = 0; i < count; i++) {
        names[u8(raw, 8 + at * count + i)]++; /* a table in planes holds the byte of all rows in a run */
    }
    int best = -1;
    for (int song = 0; song < SILENT; song++) {
        best = names[song] && (best < 0 || names[song] > names[best]) ? song : best;
    }
    NEED(best >= 0, "no region of level %zu of %s names a song", archive, layout->pack);
    return best;
}

static double song_gain(const Score *score, const Layout *layout, int song)
{
    for (size_t i = 0; i < score->gain_count; i++) {
        if (score->gains[i].song == song) {
            return score->gains[i].gain;
        }
    }
    fail("the song %d of %s has no gain", song, layout->pack);
}

static const Song *find_song(const Songs *songs, const Layout *layout, int number)
{
    for (size_t i = songs->count; i-- > 0;) {
        if (songs->items[i].number == number) {
            return &songs->items[i];
        }
    }
    fail("%s holds no song %d", layout->pack, number);
}

void music_add(Pack *pack, const Layout *layout, const Score *score, Arenas *arenas)
{
    Ints *wanted = mem(arenas->count, sizeof *wanted);
    Ints all = {0}, instruments = {0};
    for (size_t i = 0; i < arenas->count; i++) {
        const SongLevels *levels = nullptr;
        for (size_t k = 0; k < score->level_count; k++) {
            levels = !strcmp(score->levels[k].arena, arenas->items[i].id) ? &score->levels[k] : levels;
        }
        NEED(levels, "the music of %s names no levels for the arena %s", layout->pack, arenas->items[i].id);
        for (int archive = levels->first; archive <= levels->last; archive++) {
            int song = level_song(pack->source, layout, (size_t)archive, score->region);
            PUSH(&wanted[i], song);
            PUSH(&all, song);
        }
        ints_unique(&wanted[i]);
    }
    ints_unique(&all);
    Songs songs = table_songs(pack->source, score->start);
    Bank bank = bank_open(pack->source, score->bank);
    for (size_t i = 0; i < all.count; i++) {
        const Song *song = find_song(&songs, layout, all.items[i]);
        const char *path = text("music/%s/%04d.mid", pack->id, song->number);
        pack_add_from(pack, path, midi_of(song->data), song->source);
        add_instruments(&bank, song->data, &instruments);
        for (size_t k = 0; k < arenas->count; k++) {
            if (ints_index(&wanted[k], song->number) >= 0) {
                PUSH(&arenas->items[k].music, (Track){path, song_gain(score, layout, song->number), song->fade_ms});
            }
        }
    }
    ints_unique(&instruments);
    if (all.count) {
        add_bank(pack, &bank, &instruments);
    }
}
