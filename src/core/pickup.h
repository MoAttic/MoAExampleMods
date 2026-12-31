/* The pickups of a pack: monkeywars.pickup/1 with its models, HUD pictures and sounds.
 *
 * A cartridge shows a thing that a fighter picks up in one way in its story and maybe in another one in its matches. The look of the story
 * is the base one, and that of a match stands beside it as multiplayer. A thing that only a match holds has its look as the base one.
 *
 * A pack says how a pickup looks and never what it gives. So a pickup of the game takes the item of the cartridge that stands for it, and
 * every other item has an id of its own. */
#ifndef CORE_PICKUP_H
#define CORE_PICKUP_H

#include "core/cues.h"
#include "core/weapon_model.h"

enum { PICKUP_STORY, PICKUP_MATCH, PICKUP_LOOKS };

/* The scale at which all three Turok games draw a pickup that has grown to its full size. */
static const double PICKUP_SCALE = 0.35;
/* The turn of a pickup in all three games: 5 degrees in each fifteenth of a second, as degrees in a second. */
static const double PICKUP_SPIN = 75;

/* An item of the source. */
typedef struct {
    int number; /* 0 for none */
    int icon;   /* the number of its HUD picture, or 0 */
    int object; /* where several objects have the number, the one that the levels place, else 0 */
} PickupItem;

/* No cartridge has a sample for the cue announce. The two later games play a short song there, which no cue of the game can be. */

/* A pickup as a person laid it out. */
typedef struct {
    const char *id, *role;
    PickupItem items[PICKUP_LOOKS];
} PickupRow;

typedef struct {
    const char *model, *icon; /* pack paths. Without a model there is no such look, and an icon may be missing */
    double spin;              /* degrees in a second */
    int taken, back;          /* the sounds of the cues pickup and respawn, 0 for none */
} PickupLook;

typedef struct {
    const char *id, *role;
    PickupLook looks[PICKUP_LOOKS];
} Pickup;

typedef struct {
    Pickup *items;
    size_t count, room;
} Pickups;

/* Puts the model of an object into the pack once and answers its path. The mesh is in metres of a level and stands on its place. */
[[nodiscard]] const char *pickup_model(Pack *pack, const LevelPictures *pictures, const WeaponMesh *mesh, size_t object, const Json *sources);
/* Writes data/<pack>/pickups.json and the cues of each look. */
void pickups_write(Pack *pack, const Pickups *pickups, CueFinder find, const Json *sources);
/* The rules of a pickups.json that its schema cannot say. A pack may have none. */
void pickups_check(const Pack *pack);

#endif
