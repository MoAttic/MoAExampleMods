/* Forms of the PlayStation 2 hardware: VIF packets, GS texture memory and SPU sound. */
#ifndef PS2_PS2_H
#define PS2_PS2_H

#include "core/common.h"

/* The data of one UNPACK of a VIF stream: vectors of four values for the quadwords from an address of VU memory on. A 32 bit value is its
 * raw word, so the caller decides if it is a float. */
typedef struct {
    unsigned address;
    int64_t (*rows)[4];
    size_t count;
} VifUnpack;

typedef struct {
    VifUnpack *items;
    size_t count, room;
} VifUnpacks;

/* Every UNPACK of a stream, in order. The data of other commands is skipped. A stream that masks or adds is refused. */
[[nodiscard]] VifUnpacks vif_unpack(Bytes stream);

/* One index byte for each pixel of an 8 bit texture. A game sends it as a 32 bit image of another size, from the start of a page of GS
 * memory, so its bytes lie in the block order of that form. */
[[nodiscard]] Bytes gs_unswizzle(Bytes sent, size_t width, size_t height, size_t sent_width, size_t sent_height);
/* The RGBA8 colours of a palette of 256. The GS alpha of 0 to 128 becomes 0 to 255. */
[[nodiscard]] uint8_t *gs_palette(Bytes stored);

typedef struct {
    int16_t *samples;
    size_t count, loop_start;
    bool loops;
} SpuSound;

/* One channel of 16 byte blocks of 28 samples, up to its end flag or the end of the data. */
[[nodiscard]] SpuSound spu_decode(Bytes data);

#endif
