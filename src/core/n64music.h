/* Cartridge music: compact libultra sequences as MIDI files, and the bank of instruments that plays them.
 *
 * It names no game. A caller gives the offsets of its image and which songs an arena plays. The game renders the MIDI file with
 * the bank itself, so nothing is mixed down here. */
#ifndef CORE_N64MUSIC_H
#define CORE_N64MUSIC_H

#include "core/catalog.h"
#include "core/n64audio.h"

typedef struct {
    int number;
    Bytes data; /* the compact sequence */
    int fade_ms;
    Json *source;
} Song;

typedef struct {
    Song *items;
    size_t count, room;
} Songs;

/* The gain of a song, which puts it at the loudness of the stock arena songs of the game, about -20 dBFS. */
typedef struct {
    int song;
    double gain;
} SongGain;

/* The level archives that an arena stands for. */
typedef struct {
    const char *arena;
    int first, last;
} SongLevels;

/* One data row for the music of a cartridge. */
typedef struct {
    BankPlace bank;
    size_t start; /* where the songs lie in the image, in the form that songs reads */
    Songs (*songs)(const Source *source, size_t start);
    size_t region; /* the byte of a region row that names its song */
    const SongLevels *levels;
    size_t level_count;
    const SongGain *gains;
    size_t gain_count;
} Score;

/* The songs of a sound data file at start: their numbers, then for each one a header and the sequence. */
[[nodiscard]] Songs table_songs(const Source *source, size_t start);
/* Gives the arenas the songs of the levels that they stand for. The songs and their instruments go into the pack. */
void music_add(Pack *pack, const Layout *layout, const Score *score, Arenas *arenas);
/* A compact sequence as a MIDI file of format 1, one track for each of its own. */
[[nodiscard]] Bytes midi_of(Bytes sequence);

#endif
