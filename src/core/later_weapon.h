/* What the weapons of the two later Turok games share.
 *
 * A weapon record of the program names its first person model, its pickup, its HUD picture and its crosshair by number, and its ammunition
 * record names the effect that a shot starts. A model number is a row of slot 2, which stands beside the objects of slot 0.
 *
 * Part 0 of an object ends with the motion number of each clip. Part 3 of a clip starts with its rate. Part 4 is a table of events: frame,
 * kind, joint, a point and a value. Kind 0 plays the sound of the value, and kind 11 starts the effect of the value.
 *
 * The game draws a first person model at a tenth of its size and moves it by a triple of its record, times 10.24: to the right, down and
 * forward. The clips stand the weapon level with the eye, so without the triple it hides the view. The draw of the second game
 * (0x8025A0C0) and of the third (0x802DA2E0) swaps y and z of the model, which their left handed world asks, and adds the triple times
 * -10.24. Neither mirrors the model, so a view here is the stored model and its clips. A second first person model of a weapon is its view
 * in low detail, with joints and clips of its own.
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
    double splash_scale; /* world units of one stored unit of a burst radius, or 0 where nobody read it */
} LaterArsenal;

static const double LATER_METRES = 0.02; /* metres of a unit of the world */

[[nodiscard]] LaterArsenal later_arsenal(Pack *pack, const Layout *layout, bool meshes);
/* The first object with a number, and the number of an object. */
[[nodiscard]] size_t later_object(const LaterArsenal *arsenal, int number);
[[nodiscard]] int later_number(const LaterArsenal *arsenal, size_t object);
/* A still mesh of an object that lies in the world, with a unit of it in metres. */
[[nodiscard]] WeaponMesh later_still(LaterArsenal *arsenal, const char *name, size_t object, double metres, Json *sources);
/* Writes a HUD picture once and answers its path, or NULL when the cartridge has no picture with the number. */
[[nodiscard]] const char *later_hud_path(LaterArsenal *arsenal, int number);
/* The sound that an effect starts with, or -1. */
[[nodiscard]] int later_effect_sound(const LaterArsenal *arsenal, int effect);
/* The sound of a shot: that of its effect, else the first one of the fire clip, which may be a draw or a click. */
[[nodiscard]] int later_fire_sound(const LaterArsenal *arsenal, int effect, int clip_sound);

/* What a weapon record of the program says. A number that the record leaves open is -1. */
typedef struct {
    int view, pickup, icon, crosshair;
    int low;               /* the first person model in low detail */
    double shift[3];       /* of the first person model: right, down and forward */
    int effect;            /* of a shot */
    int alt_effect;        /* of the second ammunition */
    int cost;
    int found;             /* the sound of its pickup */
} LaterRecord;

/* The model in low detail of a record with a full and a light one: the light one, or -1 where the weapon has one model only. */
[[nodiscard]] int later_low_model(int full, int light);
/* Stands the view model of a weapon before the eye by the shift of its record. A weapon without a held mesh gets one from the view. */
void later_stand(Weapon *weapon, const double shift[static 3]);
/* Reads the weapon of a row. The pickup is held where the cartridge has one, else the first person model without its hands. */
[[nodiscard]] Weapon later_weapon(LaterArsenal *arsenal, const LaterRecord *record, const WeaponRow *row);

/* What an effect does to flesh: the numbers of its rows that hurt. The interval stays 0. */
[[nodiscard]] Shot later_shot(const LaterArsenal *arsenal, int effect);
/* One HUD picture as a PNG with its brightness as alpha where it has no colours. */
[[nodiscard]] Bytes later_hud(Bytes set);

#endif
