/* Cartridge sound: libultra B1 banks with VADPCM samples and effect tables.
 *
 * It names no game. A caller gives the offsets of its image and says how a sound number becomes voices. A bank used for effects
 * holds one instrument. A sound number indexes the sounds of that instrument in the order of their records in the control file.
 * The layers of an effect are mixed into one sound here.
 * Pointers in a control file count from a base that the caller gives. */
#ifndef CORE_N64AUDIO_H
#define CORE_N64AUDIO_H

#include "core/cues.h"
#include "core/sets.h"

/* What each cartridge hands its synthesizer. No program reads the 44100 that a bank itself holds. */
enum { SYNTH_RATE = 22050 };

/* One way to play a sound number: the sound of the bank and its pitch in cents, with the random swing. falloff is a word of
 * motech.cues/1, and gain is what reaches the speaker at the stored volume, where 1 is the full volume of the game. over holds the
 * further layers of an effect, which sound with it. Their swing and their falloff are not heard, since the mix is one sound. */
typedef struct Voice Voice;
struct Voice {
    int number, cents, swing_base, swing_reach;
    const char *falloff;
    double gain;
    const Voice *over;
    size_t over_count;
};

typedef struct {
    Voice *items;
    size_t count, room;
} Voices;

typedef struct {
    size_t start, length; /* of the sample frames in the image */
    size_t book;          /* offset of the predictor numbers in the image */
    size_t predictors;
    bool loops;
    uint32_t loop_start, loop_end, repeats; /* repeats is 0xffffffff for without end */
    size_t state;                           /* offset of the 16 samples that the bank stores for the loop */
} Sound;

/* A bank file with one bank: the control file and its sample file. */
typedef struct {
    Bytes data;
    size_t control, base, samples, bank, instruments;
    uint32_t *sounds; /* the sorted sound pointers of the one instrument of an effect bank */
    size_t sound_count;
} Bank;

/* Where a bank lies in the image. */
typedef struct {
    size_t control, base, samples;
} BankPlace;

[[nodiscard]] Bank bank_open(const Source *source, BankPlace place);
/* A bank whose one instrument holds the sounds of the effects. */
[[nodiscard]] Bank bank_open_effects(const Source *source, BankPlace place);
/* The offset in the image that a pointer of the control file names. */
[[nodiscard]] size_t bank_at(const Bank *bank, uint32_t pointer);
/* The sound of the wave table at an offset of the image. */
[[nodiscard]] Sound bank_wave(const Bank *bank, size_t wave_table);
/* The sound as a 16 bit mono WAV file at the rate of the synthesizer. */
[[nodiscard]] Bytes bank_wav(const Bank *bank, const Sound *sound);
/* Decodes frames of 9 bytes into 16 samples each. book holds two rows of 8 numbers for each predictor. */
[[nodiscard]] int16_t *vadpcm(Bytes data, const int *book, size_t predictors);

/* The voices of a sound number in the effect tables of a sound data file at start: sorted numbers, and for each one a set of
 * layers. One number may hold several variants. Each gives one voice with all its layers, and one with no layer is silent. */
[[nodiscard]] Voices effect_voices(const Source *source, size_t start, uint32_t key);

/* The gain of a volume step. The program keeps a table of 91 steps, from the full volume at 0 to silence at 90 by the fifth power, and
 * takes a step below 0 as the one above it. The synthesizer squares the volume it is handed. */
[[nodiscard]] double volume_gain(double step);

/* The sounds of the voices of one cue. The layers of a voice are added up at their pitch and their gain against the first one, all from
 * the start. The mix loops where its first layer loops, and another looping layer then repeats until the mix ends. A layer without a gain
 * and an empty slot of the bank play nothing and are left out. */
[[nodiscard]] CueSounds bank_cue(const Pack *pack, const Bank *bank, const Voices *voices);

#endif
