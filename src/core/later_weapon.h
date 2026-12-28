/* What the weapons of the two later Turok games share.
 *
 * A weapon record of the program names its first person model, its pickup, its HUD picture and its crosshair by number, and its ammunition
 * record names the effect that a shot starts. A model number is a row of slot 2, which stands beside the objects of slot 0.
 *
 * Part 0 of an object ends with the motion number of each clip. Part 3 of a clip starts with its rate. Part 4 is a table of events: frame,
 * kind, joint, a point and a value. Kind 0 plays the sound of the value, and kind 11 starts the effect of the value.
 *
 * The game draws a first person model at a tenth of its size and moves it by a triple of its record, times 10.24: to the right, down and
 * forward. The clips stand the weapon level with the eye, so without the triple it hides the view.
 *
 * Slot 4 holds the effects as a pool, their sorted numbers and a row of 60 bytes for each. A number may have several rows, which all start
 * at once. Slot 16 holds the HUD pictures and slot 17 their numbers. */
#ifndef CORE_LATER_WEAPON_H
#define CORE_LATER_WEAPON_H

#include "core/weapon.h"

typedef struct {
    Pack *pack;
    const Layout *layout;
    bool meshes; /* a variant keeps its nodes beside its vertices, as in the third game */
    Spans objects, huds;
    BytesList numbers, hud_numbers; /* of the objects and of the HUD pictures */
    BytesList effects;              /* the pool, the numbers and the rows */
    Ints grey;                      /* the numbers of the grey textures */
    LevelPictures pictures;
    const int *arms;                /* the numbers of the textures of the arms that the view models show */
    size_t arm_count;
} LaterArsenal;

[[nodiscard]] LaterArsenal later_arsenal(Pack *pack, const Layout *layout, bool meshes);

/* What a weapon record of the program says. A number that the record leaves open is -1. */
typedef struct {
    int view, pickup, icon, crosshair;
    double shift[3];       /* of the first person model: right, down and forward */
    int effect;            /* of a shot */
    int alt_effect;        /* of the second ammunition */
    int capacity, cost;
    int found;             /* the sound of its pickup */
} LaterRecord;

/* Reads the weapon of a row. The pickup is held where the cartridge has one, else the first person model without its hands. */
[[nodiscard]] Weapon later_weapon(LaterArsenal *arsenal, const LaterRecord *record, const WeaponRow *row);

/* What an effect does to flesh: the numbers of its rows that hurt. The interval stays 0. */
[[nodiscard]] Shot later_shot(const LaterArsenal *arsenal, int effect);
/* One HUD picture as a PNG with its brightness as alpha where it has no colours. */
[[nodiscard]] Bytes later_hud(Bytes set);

#endif
