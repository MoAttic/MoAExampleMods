/* The weapons of the third game.
 *
 * The program lists 27 records of 100 bytes. The half words at byte 12 are the numbers of the first person model, of a light one for a split
 * screen, of the store and of the HUD picture. Bytes 22 and 24 name the pickup and the crosshair. The words at bytes 40 and 44 point at the
 * ammunition of the story and of a match: the store, the most rounds, the effect of a shot, the shots of a burst and the rounds that it takes.
 * The match counts on a fighter with 100 points of health, as this pack does, so its numbers hold here as they are.
 *
 * Left out are record 3, which is the Razor Wind of record 1 again, and record 25, the Energy Grapple, which pulls the player and hurts nobody.
 * The Spear of record 4 and the claw of record 26 have the light model alone. */
#include "core/later_weapon.h"
#include "games/games.h"
#include "games/turok3/turok3.h"

enum { LIST = 0x8010BAD8, RECORD = 100, COUNT_OF_RECORDS = 27, PROGRAM = 0x7FFFF400,
       FOUND = 550 /* the sound that the pickup table at 0x800FFEA0 names for every weapon */ };

#define BRASS {255, 214, 140}
#define PLASMA {110, 200, 255}
#define FLAME {255, 130, 40}
#define STEEL {200, 210, 220}
#define MIND {190, 120, 255}

/* Turns that lay a held model along +z. */
#define FLAT {{0.5, 0.5, -0.5, 0.5}}         /* it lies on its side with the barrel to its right */
#define FLAT_LEFT {{-0.5, -0.5, -0.5, 0.5}}  /* it lies on its side with the barrel to its left */
#define UPRIGHT {{0.7071068, 0, 0, 0.7071068}} /* a blade that points up */
#define LEANING {{0, 0, -0.5591929, 0.8290376}} /* a bow that lies nearly level before the eye */

/* The textures of the arms, sleeves, gloves and fingers. */
static const int ARMS[] = {1744, 1745, 1746, 1747, 1777, 1778, 1779, 1780, 1781, 1791, 1796, 1797, 1798, 1807, 1809};

static const Vec GRIP = {{0.5, 0.35, 0.25}};
static const WeaponBot CLOSE = {0, 4, 1, 0}, SHORT = {0, 25, 1, 0.3}, MIDDLE = {3, 60, 1.2, 0.5}, LONG = {8, 120, 1.2, 0.6},
                       BLAST = {8, 60, 1, 0.8};

static const WeaponRow ROWS_OF_THE_GAME[] = {
    {.view = 1201, .id = "tomahawk", .title = "Tomahawk", .pool = "none", .group = "melee", .archetype = "melee_swing",
     .length = 0.6, .turn = UPRIGHT,
     .grip = {{0.5, 0.5, 0.15}}, .colour = STEEL, .bot = CLOSE,
     .modes = {{.kind = "melee", .trigger = "auto", .factor = 1.6, .range = 4.5, .kick = 0.03}}},
    {.view = 1202, .id = "razor_wind", .title = "Razor Wind", .pool = "none", .group = "thrown", .archetype = "boomerang",
     .length = 0.6, .turn = NO_TURN,
     .grip = {{0.5, 0.5, 0.1}}, .colour = STEEL, .bot = MIDDLE,
     .modes = {{.kind = "projectile", .trigger = "single", .damage = 50, .interval = 1.2, .speed = 45, .life = 1.5, .turn_rate = 720,
                .range = 70, .bounces = 3, .flight_size = 0.6}}},
    {.view = 1203, .id = "blade", .title = "Blade", .pool = "none", .group = "melee", .archetype = "melee_swing",
     .length = 0.7,
     .turn = UPRIGHT, .grip = {{0.5, 0.5, 0.12}},
     .colour = STEEL, .bot = CLOSE,
     .modes = {{.kind = "melee", .trigger = "auto", .factor = 1.6, .range = 4.5, .kick = 0.03}}},
    {.view = 6223, .id = "spear", .title = "Spear", .pool = "none", .group = "melee", .archetype = "melee_swing",
     .length = 1.5, .turn = NO_TURN,
     .grip = {{0.5, 0.5, 0.35}}, .colour = STEEL, .bot = CLOSE,
     .modes = {{.kind = "melee", .trigger = "auto", .factor = 1.5, .interval = 0.7, .range = 6, .kick = 0.03}}},
    {.view = 1205, .id = "bow", .title = "Bow", .pool = "arrows", .group = "arrows", .archetype = "projectile",
     .length = 1.2,
     .turn = LEANING, .grip = {{0.5, 0.5, 0.5}}, .colour = STEEL, .bot = LONG,
     .modes = {{.kind = "projectile", .trigger = "charge", .factor = 2.2, .windup = 0.6, .range = 150, .cost = 2, .flight_object = 454,
                .flight_size = 0.9}}},
    {.view = 1206, .id = "storm_bow", .title = "Storm Bow", .pool = "arrows", .group = "arrows", .archetype = "projectile",
     .length = 1.2,
     .turn = NO_TURN, .grip = {{0.5, 0.3, 0.3}}, .colour = PLASMA, .bot = LONG,
     .modes = {{.kind = "projectile", .trigger = "single", .factor = 1.4, .range = 150, .cost = 2, .flight_object = 455,
                .flight_size = 0.9}}},
    {.view = 1207, .id = "tek_bow", .title = "Tek Bow", .pool = "arrows", .group = "arrows", .archetype = "projectile",
     .length = 1.2,
     .turn = LEANING, .grip = {{0.5, 0.5, 0.5}}, .colour = FLAME, .bot = LONG,
     .modes = {{.kind = "explosive", .trigger = "charge", .splash = 45, .splash_radius = 5, .windup = 0.7, .range = 150, .cost = 4,
                .flight_object = 457, .flight_size = 0.9}}},
    {.view = 1208, .id = "pistol", .title = "Pistol", .pool = "bullets", .group = "bullets", .archetype = "hitscan",
     .start = 50, .pickup = 50, .length = 0.32,
     .turn = FLAT, .grip = {{0.5, 0.35, 0.15}}, .colour = BRASS, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 1.2, .spread = 0.5, .range = 120, .pitch = 0.8, .kick = 0.02}}},
    {.view = 1209, .id = "mag_60", .title = "Mag 60", .pool = "bullets", .group = "bullets", .archetype = "hitscan",
     .start = 50, .pickup = 50, .length = 0.36,
     .turn = NO_TURN, .grip = GRIP, .colour = BRASS, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 1.2, .spread = 1.2, .range = 120, .cost = 1, .pitch = 1.2, .kick = 0.03}}},
    {.view = 1210, .id = "silenced_pistol", .title = "Silenced Pistol", .pool = "bullets",
     .group = "bullets", .archetype = "hitscan", .suppressed = true,
     .start = 50, .pickup = 50,
     .length = 0.45, .turn = NO_TURN, .grip = GRIP, .colour = STEEL, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "auto", .range = 140, .pitch = 0.6, .kick = 0.015}}},
    {.view = 1211, .id = "assault_rifle", .title = "Assault Rifle", .pool = "bullets", .group = "bullets", .archetype = "hitscan",
     .start = 50, .pickup = 50,
     .length = 0.95, .turn = FLAT, .grip = {{0.5, 0.3, 0.45}}, .colour = BRASS, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "auto", .spread = 1.2, .range = 140, .pitch = 0.7, .kick = 0.02}}},
    {.view = 1212, .id = "firestorm_cannon", .title = "Firestorm Cannon", .pool = "energy", .group = "energy", .archetype = "hitscan",
     .start = 50, .pickup = 50,
     .length = 0.95, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "spin", .factor = 1.8, .interval = 0.07, .windup = 0.6, .spread = 2, .range = 100,
                .pitch = 0.3, .kick = 0.02}}},
    {.view = 1213, .id = "sniper_rifle", .title = "Sniper Rifle", .pool = "bullets", .group = "bullets", .archetype = "hitscan",
     .start = 15, .pickup = 20,
     .length = 1.3, .turn = NO_TURN, .grip = GRIP, .colour = BRASS, .bot = {30, 200, 1.4, 0.8},
     .modes = {{.kind = "hitscan", .trigger = "single", .factor = 1.5, .head = 3, .range = 400, .cost = 5, .pitch = 3.5, .kick = 0.07}}},
    {.view = 1214, .id = "shotgun", .title = "Shotgun", .pool = "bullets", .group = "bullets", .archetype = "hitscan",
     .start = 20, .pickup = 25, .length = 0.95,
     .turn = FLAT, .grip = {{0.5, 0.3, 0.4}}, .colour = BRASS, .bot = SHORT,
     .modes = {{.kind = "hitscan", .trigger = "auto", .spread = 5, .range = 60, .cost = 2, .pitch = 2.5, .kick = 0.06}}},
    {.view = 1216, .id = "fireswarm", .title = "Fireswarm", .pool = "bullets", .group = "bullets", .archetype = "hitscan",
     .start = 20, .pickup = 25,
     .length = 0.95, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = SHORT,
     .modes = {{.kind = "hitscan", .trigger = "auto", .damage = 14, .splash = 25, .splash_radius = 3, .spread = 4, .range = 70, .cost = 5,
                .pitch = 3, .kick = 0.07}}},
    {.view = 1215, .id = "shredder", .title = "Shredder", .pool = "bullets", .group = "bullets", .archetype = "hitscan",
     .start = 20, .pickup = 25, .length = 0.95,
     .turn = NO_TURN, .grip = GRIP, .colour = BRASS, .bot = SHORT,
     .modes = {{.kind = "hitscan", .trigger = "auto", .spread = 3.5, .range = 60, .cost = 3, .pitch = 2.5, .kick = 0.06}}},
    {.view = 1220, .id = "vampire_gun", .title = "Vampire Gun", .pool = "bio", .group = "bio", .archetype = "beam",
     .length = 0.8, .turn = FLAT_LEFT, .grip = {{0.5, 0.5, 0.4}}, .colour = {255, 50, 60}, .bot = {0, 9, 1, 0},
     .modes = {{.kind = "beam", .trigger = "auto", .damage = 9, .interval = 0.12, .range = 10, .kick = 0.01}}},
    {.view = 1217, .id = "grenade_launcher", .title = "Grenade Launcher", .pool = "explosives",
     .group = "explosives", .archetype = "projectile",
     .start = 5, .pickup = 5,
     .length = 0.85, .turn = FLAT, .grip = {{0.5, 0.3, 0.3}}, .colour = FLAME, .bot = BLAST,
     .modes = {{.kind = "explosive", .trigger = "single", .splash_radius = 7, .range = 80, .bounces = 4, .flight_size = 0.35,
                .pitch = 1.5, .kick = 0.05}}},
    {.view = 1218, .id = "rpg", .title = "RPG", .pool = "explosives", .group = "explosives", .archetype = "projectile",
     .start = 5, .pickup = 5, .length = 1.2,
     .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = BLAST,
     .modes = {{.kind = "explosive", .trigger = "single", .splash_radius = 8, .life = 8, .range = 200, .flight_object = 2304,
                .flight_size = 0.9, .pitch = 2.5, .kick = 0.07}}},
    {.view = 1219, .id = "napalm_cannon", .title = "Napalm Cannon", .pool = "explosives", .group = "explosives", .archetype = "projectile",
     .start = 5, .pickup = 5,
     .length = 1, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = BLAST,
     .modes = {{.kind = "explosive", .trigger = "single", .damage = 20, .splash = 65, .splash_radius = 8, .range = 80, .flight_object = 2189,
                .flight_size = 0.4, .pitch = 2, .kick = 0.06}}},
    {.view = 1226, .id = "cerebral_bore", .title = "Cerebral Bore", .pool = "cerebral", .group = "cerebral", .archetype = "projectile",
     .length = 0.85, .turn = FLAT_LEFT, .grip = {{0.5, 0.1, 0.3}}, .colour = MIND, .bot = LONG,
     .modes = {{.kind = "homing", .trigger = "single", .damage = 100, .interval = 1.6, .speed = 18, .life = 8, .turn_rate = 200,
                .range = 120, .flight_object = 670, .flight_size = 0.35, .kick = 0.02}}},
    {.view = 1227, .id = "cerebral_burst", .title = "Cerebral Burst", .pool = "bio", .group = "power", .archetype = "projectile",
     .length = 0.85, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = LONG,
     .modes = {{.kind = "homing", .trigger = "single", .damage = 60, .interval = 1.8, .speed = 18, .life = 8, .turn_rate = 200,
                .splash = 80, .splash_radius = 6, .range = 120, .cost = 15, .flight_object = 670, .flight_size = 0.35, .kick = 0.02}}},
    {.view = 1228, .id = "cerebral_possessor", .title = "Cerebral Possessor", .pool = "bio", .group = "power", .archetype = "projectile",
     .length = 0.85, .turn = NO_TURN, .grip = GRIP, .colour = {120, 255, 110}, .bot = LONG,
     .modes = {{.kind = "homing", .trigger = "single", .damage = 80, .interval = 1.4, .speed = 24, .life = 8, .turn_rate = 260,
                .range = 120, .cost = 15, .flight_object = 670, .flight_size = 0.35, .kick = 0.02}}},
    {.view = 1222, .id = "psg", .title = "PSG", .pool = "super", .group = "super", .archetype = "projectile",
     .length = 1.1,
     .turn = NO_TURN, .grip = GRIP, .colour = {200, 128, 255}, .bot = {15, 100, 1, 0.5},
     .modes = {{.kind = "explosive", .trigger = "single", .damage = 100, .interval = 2.5, .splash = 180, .splash_radius = 14, .speed = 40,
                .life = 5, .range = 200, .flight_size = 1, .pitch = 4, .kick = 0.1}}},
    {.view = 6229, .id = "claw", .title = "Claw", .pool = "none", .group = "melee", .archetype = "melee_swing",
     .length = 0.5,
     .turn = NO_TURN, .grip = {{0.5, 0.6, 0.3}},
     .hands = 1U << 5 | 1U << 6, .colour = STEEL, .bot = CLOSE,
     .modes = {{.kind = "melee", .trigger = "auto", .factor = 1.5, .interval = 0.7, .range = 4.5, .kick = 0.03}}},
};

static int number_at(Bytes record, size_t at)
{
    unsigned out = be16(record, at);
    return out && out != 0xFFFF ? (int)out : -1;
}

/* The record of a first person model, or of a light one where the record has no other. */
static LaterRecord read_record(const Source *source, int view)
{
    for (size_t i = 0; i < COUNT_OF_RECORDS; i++) {
        size_t start = be32(source->data, LIST - PROGRAM + 4 * i) - PROGRAM;
        Bytes record = cut(source->data, start, start + RECORD);
        int full = number_at(record, 12), light = number_at(record, 14);
        if (full != view && (full >= 0 || light != view)) {
            continue;
        }
        LaterRecord out = {.view = view, .icon = number_at(record, 18), .pickup = number_at(record, 22), .crosshair = number_at(record, 24),
                           .effect = -1, .alt_effect = -1, .found = FOUND,
                           .shift = {be_float(record, 48), be_float(record, 52), be_float(record, 56)}};
        uint32_t story = be32(record, 40), match = be32(record, 44), at = match ? match : story;
        if (at) {
            Bytes ammo = cut(source->data, at - PROGRAM, at - PROGRAM + 8);
            out.effect = be16s(ammo, 4);
        }
        return out;
    }
    fail("no weapon record names the model %d", view);
}

const WeaponRow *turok3_weapon_at(size_t index) { return index < COUNT(ROWS_OF_THE_GAME) ? &ROWS_OF_THE_GAME[index] : nullptr; }

void turok3_weapons(Pack *pack, CueFinder find)
{
    LaterArsenal arsenal = later_arsenal(pack, &TUROK3, true);
    arsenal.arms = ARMS;
    arsenal.arm_count = COUNT(ARMS);
    WeaponEntries entries = {0};
    for (size_t i = 0; i < COUNT(ROWS_OF_THE_GAME); i++) {
        LaterRecord record = read_record(pack->source, ROWS_OF_THE_GAME[i].view);
        Weapon weapon = later_weapon(&arsenal, &record, &ROWS_OF_THE_GAME[i]);
        PUSH(&entries, weapon_write(pack, &arsenal.pictures, &weapon, find));
    }
    catalog_add_weapons(pack, &entries);
}
