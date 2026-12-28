/* The coder of the tracked light files. It writes whole numbers as one stream of bits and loses nothing. MonkeyWars holds its reader in
 * packaging/native/inst_light_code.c, and both work on whole numbers alone, so every machine learns the same.
 *
 * A bit is guessed from several views, such as how much the texels beside one differ. Each view remembers how often the bit was set under it,
 * and the coder learns how far to trust each view. */
#ifndef CORE_LIGHT_CODE_H
#define CORE_LIGHT_CODE_H

#include "core/common.h"

enum {
    CODE_PLACES = 40, /* the bits of one number that are told apart */
    CODE_VIEWS = 6,   /* the most views of one model */
    CODE_TAPS = 16,   /* the most numbers that a guess is made of */
    CODE_CHANCES = 4096,
};

typedef struct {
    Buffer out;
    uint64_t low;
    uint32_t range;
    uint8_t cache;
    size_t held;
    int16_t leanings[CODE_CHANCES]; /* the leaning of each chance */
} Coder;

[[nodiscard]] Coder coder_open(void);
/* The bytes of the stream. Nothing may be written after it. */
[[nodiscard]] Bytes coder_close(Coder *coder);

/* How often a bit was set, of 65536, and how many bits that comes from. */
typedef struct {
    uint16_t set, seen;
} CodeBit;

typedef struct {
    CodeBit *bits[CODE_VIEWS];
    const int *sizes;
    size_t views;
    int most; /* the bits after which a view learns no slower */
    int32_t (*trust)[CODE_PLACES][CODE_VIEWS];
} CodeModel;

/* sizes tells how many cases each view has, and must outlive the model. mixes is how many sets of trust it keeps. */
[[nodiscard]] CodeModel code_model(const int *sizes, size_t views, size_t mixes, int most);
/* Writes one bit. cases names the case of each view. */
void code_bit(Coder *coder, CodeModel *model, const int *cases, int mix, int place, bool value);
/* Writes a number from -255 to 255. */
void code_number(Coder *coder, CodeModel *model, const int *cases, int mix, int value);

/* A guess that learns: a weighed sum of the numbers beside a value. */
typedef struct {
    int32_t weights[CODE_TAPS]; /* 65536 is one */
} Guess;
/* The sum in sixteenths. */
[[nodiscard]] int guess_sum(const Guess *guess, const int *taps, size_t count);
/* Learns from how much the sum was too small. haste is larger for a guess that learns faster. */
void guess_learn(Guess *guess, const int *taps, size_t count, int miss, int haste);

/* What the views are made of. */
/* A number as one of 9 cases, with 4 for none and those below it for less than none. */
[[nodiscard]] int code_side(int value);
/* A size as one of 12 cases. */
[[nodiscard]] int code_grade(int size);
/* A size as one of 5 cases. */
[[nodiscard]] int code_step(int size);

#endif
