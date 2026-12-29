/* What the pickups of the two later Turok games share.
 *
 * The program lists its items in tables of several strides. Each row starts with a pointer to its names, then come the number of the item,
 * the sound at the one who takes it and a short song that has no place, each in 16 bits. The number is that of the model too. */
#ifndef CORE_LATER_PICKUP_H
#define CORE_LATER_PICKUP_H

#include "core/later_weapon.h"
#include "core/pickup.h"

typedef struct {
    uint32_t at; /* where the program loads it */
    size_t stride, count;
} ItemTable;

typedef struct {
    uint32_t program; /* what an address of the program is ahead of its place in the image */
    const ItemTable *tables;
    size_t table_count;
    bool (*turns)(int number, bool match); /* whether an item turns on its place */
    int back[PICKUP_LOOKS];                /* the sound of an item that comes back, in the story and in a match, or 0 */
} ItemRules;

/* The row of an item. */
typedef struct {
    Span span;
    int taken; /* its sound, 0 for none */
} ItemFacts;

/* Reads the row of an item. One that no table lists is refused. */
[[nodiscard]] ItemFacts later_item(const Source *source, const ItemRules *rules, int number);
/* Writes the pickups of the rows. */
void later_pickups(LaterArsenal *arsenal, const ItemRules *rules, const PickupRow *rows, size_t count, CueFinder find);

#endif
