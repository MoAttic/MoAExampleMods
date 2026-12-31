/* A weapon of a pack: monkeywars.weapon/1 with its models, clips, pictures and sounds.
 *
 * A converter reads what its cartridge holds into a Weapon, and weapon_write puts the files into the pack. A shot takes its numbers from
 * the cartridge. A ModeRow is what a person wrote on top: how the shot flies, how it is triggered and how it is tuned for a fighter with
 * 100 points of health.
 *
 * Two sizes of a metre meet here. The game draws a figure at 100 units for each metre and a level at 50. The models that a fighter holds
 * count as a figure does. A range, a speed, a burst, a light and what flies count as a level does. */
#ifndef CORE_WEAPON_H
#define CORE_WEAPON_H

#include "core/catalog.h"
#include "core/cues.h"
#include "core/weapon_model.h"

/* What a cartridge says of one shot, in metres, seconds and points of health. */
typedef struct {
    double damage; /* of one pellet or projectile */
    double splash, splash_radius;
    double spread; /* degrees, the half angle of the cone */
    double speed, gravity, life;
    double interval; /* from shot to shot */
    int pellets, cost;
} Shot;

/* The object 0 of a source in a row, where 0 says that there is none. */
enum { FIRST_OBJECT = -1 };

/* One way to fire, as a person tuned it. A field of 0 takes the number of the cartridge. */
typedef struct {
    const char *kind, *trigger;
    const char *attack; /* how a body uses it: swing, stab or throw, or NULL for a gun and a bow */
    const char *pool;   /* the other pool that the second mode of an ammo_swap draws on, NULL in every other mode */
    double damage;
    double factor; /* times the damage of the cartridge, 0 for once */
    double interval, windup, spread, range;
    double splash, splash_radius;
    double speed, gravity, life;
    double turn_rate; /* over 0 for homing, and for a projectile that comes back to the hand */
    double pitch, kick; /* the recoil */
    double head, limb;  /* 0 for twice at the head and for the full damage at a limb */
    int pellets, cost, bounces;
    int flight_object;  /* the source object that flies, FIRST_OBJECT, or 0 for a bolt in the colour of the weapon */
    double flight_size; /* metres of its longest side beside a figure */
} ModeRow;

typedef struct {
    double range_min, range_max, weight, lead;
} WeaponBot;

/* A weapon as a person described it. view is the number that the cartridge gives its first person model. */
typedef struct {
    int view;
    const char *id, *title;
    const char *pool;       /* what feeds it: none, a store of the game or a pool of core/ammo_pool.h */
    const char *group;      /* the weapons it stands with in a menu, which gives its keys: a store, a pool, power, thrown or melee */
    const char *second_button; /* mode_swap, fire or ammo_swap with two modes, NULL with one */
    bool suppressed;        /* no flash and no tracer gives a shot away, and it is not heard from afar */
    int start, pickup;      /* rounds of a store of the game. A pool has its own */
    double length;          /* metres of the longest side of the held model */
    Quat turn;              /* that lays the barrel of the held model along +z */
    Vec grip;               /* the place of the palm as a share of the box around the held model */
    bool holds_view;        /* the first person model is held, although there is a pickup */
    uint32_t hands;         /* the joints of the first person model that a held model made from it leaves out */
    uint8_t colour[3];      /* of its shots and of their light */
    WeaponBot bot;
    ModeRow modes[2];       /* the second one has no kind when there is none */
} WeaponRow;

typedef struct {
    const char *name; /* idle, raise, lower, fire, reload, empty, alt_fire, spin_up or charge */
    Poses frames;     /* in the space of a mesh */
    double rate;      /* frames in a second */
} WeaponClip;

typedef struct {
    WeaponClip *items;
    size_t count, room;
} WeaponClips;

/* A sound number of the source for a cue of the weapon. */
typedef struct {
    const char *cue;
    int64_t number;
} WeaponCue;

typedef struct {
    WeaponCue *items;
    size_t count, room;
} WeaponCues;

/* What a cartridge holds for one weapon. */
typedef struct {
    const WeaponRow *row;
    WeaponMesh view;     /* posed as in the first frame of idle */
    WeaponMesh low;      /* the view in low detail. Without batches the source has one model */
    WeaponClips low_clips; /* of low, under the names of clips */
    WeaponClips clips;   /* idle, raise, lower and fire at least */
    Vec eye;             /* the origin of the view model before the eye, in metres of a figure */
    WeaponArms arms;     /* of the view model */
    WeaponMesh held;     /* still. Without batches the view model without its arms is held */
    const char *icon, *crosshair; /* pack paths. Without an icon the held model is drawn, and a crosshair may be missing */
    Shot shots[2];
    const WeaponMesh *flights[2]; /* a still mesh that points along +z, or NULL for a bolt */
    WeaponCues cues;
    Json *sources;
} Weapon;

/* The length of what a mode throws, in the metres of a level. A row counts in those of a figure, where a fighter is half as tall. */
[[nodiscard]] double weapon_flight_length(const ModeRow *mode);
/* The clip with a name, or NULL. */
[[nodiscard]] const WeaponClip *weapon_clip(const WeaponClips *clips, const char *name);
/* Writes the files of a weapon and its rows of the cue table. */
[[nodiscard]] WeaponEntry weapon_write(Pack *pack, LevelPictures *pictures, const Weapon *weapon, CueFinder find);
/* The rules of a weapon.json that its schema cannot say, for a pack whose overlays are applied. pools is the list of its pack.json.
 * used gets the ammo_pool of the weapon and that of its second ammunition, or none without one. */
void weapon_check(const Pack *pack, const Json *pools, const char *id, const char *path, const char *used[static 2]);

#endif
