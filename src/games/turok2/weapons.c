/* The weapons of the second game.
 *
 * The program holds 35 records of 84 bytes. A record starts with a table of its names, then come the numbers of the first person model, the
 * HUD picture, one that is not read here, the pickup, one more, and the crosshair. The words at bytes 32 and 36 point at the ammunition: the
 * store, the most rounds, the effect of a shot and the rounds that it takes. A weapon with two has its special rounds first.
 *
 * Record 19 is the gun of the animal that the player rides. It has no raise, no lower, no picture and no pickup, so it is no weapon to carry.
 * The records 24 to 34 are the weapons of the matches of the game, with models of their own. Only the three that the story has no
 * counterpart for stand here: the crossbow, the assault rifle and the claw of the raptor. The others give the story weapon of their name
 * its view in low detail.
 *
 * The catalog gives each row its first person model, its pickup and the time of a shot. It counts the weapons by the pointer table of the
 * game, which is not the order of the records, so a record is found by its model. A beam hurts by the tick, which is no shot, so its
 * row times it. */
#include "core/later_weapon.h"
#include "core/normalization.h"
#include "games/games.h"
#include "games/turok2/turok2.h"

enum { RECORDS = 0x800B341C, RECORD = 84, COUNT_OF_RECORDS = 35, PROGRAM = 0x7FFFF400,
       FOUND = 5000 /* the sound that the pickup table at 0x800B1B30 names for every weapon */ };

#define BRASS {255, 214, 140}
#define PLASMA {110, 200, 255}
#define FLAME {255, 130, 40}
#define STEEL {200, 210, 220}
#define TOXIN {120, 255, 110}

/* Turns that lay a held model along +z. */
#define BACKWARD {{0, 1, 0, 0}}              /* its barrel points at the holder */
#define SLANTED_BACK {{-0.3826834, 0.9238795, 0, 0}} /* backward, and it leans by 45 degrees */
#define LEANING {{0, 0, -0.5735764, 0.8191520}}      /* a bow that lies nearly level before the eye */

/* The textures of the arms, hands and fingers. */
static const int ARMS[] = {1598, 1604, 1605, 1606, 1633, 1634, 1648};

/* A weapon of the story and the weapon of the matches with the same name, by their numbers in the catalog. */
static const int PAIRS[][2] = {{7, 25}, {10, 27}, {11, 28}, {13, 29}, {15, 30}, {16, 31}, {17, 32}, {18, 33}};

static const Vec GRIP = {{0.5, 0.35, 0.25}};
static const WeaponBot CLOSE = {0, 4, 1, 0}, SHORT = {0, 25, 1, 0.3}, MIDDLE = {3, 60, 1.2, 0.5}, LONG = {8, 120, 1.2, 0.6},
                       BLAST = {8, 60, 1, 0.8};

typedef struct {
    int number; /* of the weapon in the catalog */
    WeaponRow row;
} NumberedRow;

/* A fighter of the story takes more hits than one of a match with 100 points, so most rounds hurt more here: the factor. */
static const NumberedRow ROWS_OF_THE_GAME[] = {
    {0, {.id = "talon", .title = "Talon", .pool = "none", .group = "melee",
     .length = 0.5,
     .turn = NO_TURN, .grip = {{0.5, 0.4, 0.2}},
     .colour = STEEL, .bot = CLOSE,
     .modes = {{.kind = "melee", .trigger = "auto", .attack = "swing", .damage = 30, .range = 4, .kick = 0.02}}}},
    {1, {.id = "war_blade", .title = "War Blade", .pool = "none", .group = "melee",
     .length = 1.1, .turn = NO_TURN,
     .grip = {{0.5, 0.4, 0.2}}, .colour = STEEL, .bot = CLOSE,
     .modes = {{.kind = "melee", .trigger = "auto", .attack = "swing", .damage = 50, .range = 4.5, .kick = 0.03}}}},
    {2, {.id = "bow", .title = "Bow", .pool = "arrows", .group = "arrows",
     .length = 1.2,
     .turn = LEANING, .grip = {{0.5, 0.5, 0.5}}, .colour = STEEL, .bot = LONG,
     .modes = {{.kind = "projectile", .trigger = "draw", .factor = 3.5, .windup = 0.6, .range = 150, .flight_object = 9,
                .flight_size = 0.9}}}},
    {3, {.id = "tek_bow", .title = "Tek Bow", .pool = "arrows", .group = "arrows", .second_button = "ammo_swap",
     .length = 1.2,
     .turn = SLANTED_BACK, .grip = {{0.5, 0.5, 0.4}}, .colour = FLAME, .bot = LONG,
     .modes = {{.kind = "projectile", .trigger = "draw", .factor = 3.5, .windup = 0.6, .range = 150, .flight_object = 9,
                .flight_size = 0.9},
               {.kind = "explosive", .pool = "tek_arrows", .trigger = "draw", .damage = 30, .windup = 0.6, .splash = 60,
                .splash_radius = 5, .range = 150, .flight_object = 9, .flight_size = 0.9}}}},
    {4, {.id = "pistol", .title = "Pistol", .pool = "bullets", .group = "bullets",
     .start = 50, .pickup = 50, .length = 0.34,
     .turn = NO_TURN, .grip = {{0.5, 0.35, 0.15}}, .colour = BRASS, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 3, .spread = 0.5, .range = 120, .pitch = 0.8, .kick = 0.02}}}},
    {5, {.id = "mag_60", .title = "Mag 60", .pool = "bullets", .group = "bullets",
     .start = 50, .pickup = 50, .length = 0.36,
     .turn = NO_TURN, .grip = {{0.5, 0.25, 0.12}}, .colour = BRASS, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 1.6, .range = 120, .pitch = 1.2, .kick = 0.03}}}},
    {6, {.id = "tranquilizer", .title = "Tranquilizer Gun", .pool = "bio", .group = "bio",
     .length = 0.6, .turn = NO_TURN, .grip = {{0.5, 0.35, 0.38}}, .colour = TOXIN, .bot = MIDDLE,
     .modes = {{.kind = "projectile", .trigger = "single", .damage = 35, .speed = 120, .range = 120, .cost = 4, .flight_size = 0.3,
                .kick = 0.01}}}},
    {7, {.id = "charge_dart_rifle", .title = "Charge Dart Rifle", .pool = "energy", .group = "energy",
     .start = 30,
     .pickup = 30, .length = 0.9, .turn = NO_TURN, .grip = {{0.5, 0.2, 0.35}}, .colour = PLASMA, .bot = MIDDLE,
     .modes = {{.kind = "projectile", .trigger = "charge", .damage = 65, .windup = 0.9, .speed = 140, .life = 2, .range = 120, .cost = 3,
                .flight_size = 0.4, .kick = 0.02}}}},
    {8, {.id = "shotgun", .title = "Shotgun", .pool = "bullets", .group = "bullets", .second_button = "ammo_swap",
     .start = 20, .pickup = 25, .length = 0.95,
     .turn = NO_TURN, .grip = {{0.5, 0.3, 0.42}}, .colour = BRASS, .bot = SHORT,
     .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 2.4, .range = 60, .pitch = 2.5, .kick = 0.06},
               {.kind = "hitscan", .pool = "explosive_shells", .trigger = "auto", .factor = 1.5, .splash = 30, .splash_radius = 3,
                .range = 80,
                .pitch = 3, .kick = 0.07}}}},
    {9, {.id = "shredder", .title = "Shredder", .pool = "bullets", .group = "bullets", .second_button = "ammo_swap",
     .start = 20, .pickup = 25, .length = 0.95,
     .turn = NO_TURN, .grip = {{0.5, 0.25, 0.15}}, .colour = BRASS, .bot = SHORT,
     .modes = {{.kind = "hitscan", .trigger = "auto", .damage = 11, .pellets = 6, .spread = 4, .range = 70, .cost = 2, .pitch = 2.5,
                .kick = 0.06},
               {.kind = "hitscan", .pool = "explosive_shells", .trigger = "auto", .damage = 25, .splash = 45, .splash_radius = 4,
                .range = 80, .pitch = 3,
                .kick = 0.07}}}},
    {10, {.id = "plasma_rifle", .title = "Plasma Rifle", .pool = "energy", .group = "energy",
     .start = 40, .pickup = 40,
     .length = 1.1, .turn = NO_TURN, .grip = {{0.5, 0.25, 0.62}}, .colour = PLASMA, .bot = LONG,
     .modes = {{.kind = "projectile", .trigger = "auto", .factor = 1.6, .speed = 180, .life = 2, .range = 150, .cost = 2,
                .flight_size = 0.7, .pitch = 1, .kick = 0.03}}}},
    {11, {.id = "firestorm_cannon", .title = "Firestorm Cannon", .pool = "energy", .group = "energy",
     .start = 50, .pickup = 50,
     .length = 0.9, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "spin", .damage = 9, .windup = 0.6, .pellets = 1, .range = 90,
                .pitch = 0.3, .kick = 0.02}}}},
    {12, {.id = "sunfire_pod", .title = "Sunfire Pod", .pool = "bio", .group = "bio",
     .length = 0.25, .turn = NO_TURN, .grip = {{0.5, 0.5, 0.5}}, .colour = {255, 240, 170}, .bot = BLAST,
     .modes = {{.kind = "explosive", .trigger = "single", .attack = "throw", .damage = 20, .splash = 55, .splash_radius = 6, .range = 60, .cost = 6,
                .flight_object = 1, .flight_size = 0.3}}}},
    {13, {.id = "cerebral_bore", .title = "Cerebral Bore", .pool = "cerebral", .group = "cerebral",
     .length = 0.85, .turn = NO_TURN, .grip = {{0.5, 0.1, 0.3}}, .colour = {190, 120, 255}, .bot = LONG,
     .modes = {{.kind = "homing", .trigger = "single", .damage = 100, .speed = 18, .life = 8, .turn_rate = 200,
                .range = 120, .head = 2, .flight_object = 19, .flight_size = 0.35, .kick = 0.02}}}},
    {14, {.id = "pfm_layer", .title = "P.F.M. Layer", .pool = "mines", .group = "mines",
     .length = 0.8, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = {0, 20, 0.5, 0},
     .modes = {{.kind = "explosive", .trigger = "single", .damage = 40, .splash = 90, .splash_radius = 6, .speed = 12, .gravity = 30,
                .life = 25, .range = 20, .flight_object = 33, .flight_size = 0.5}}}},
    {15, {.id = "grenade_launcher", .title = "Grenade Launcher", .pool = "explosives", .group = "explosives",
     .start = 5, .pickup = 5,
     .length = 0.85, .turn = NO_TURN, .grip = {{0.5, 0.3, 0.3}}, .colour = FLAME, .bot = BLAST,
     .modes = {{.kind = "explosive", .trigger = "single", .splash = 75, .splash_radius = 7, .range = 80, .bounces = 4,
                .flight_object = FIRST_OBJECT, .flight_size = 0.35, .pitch = 1.5, .kick = 0.05}}}},
    {16, {.id = "scorpion_launcher", .title = "Scorpion Launcher", .pool = "explosives", .group = "explosives",
     .start = 5,
     .pickup = 5, .length = 1.1, .turn = NO_TURN, .grip = {{0.5, 0.15, 0.15}}, .colour = FLAME, .bot = BLAST,
     .modes = {{.kind = "homing", .trigger = "auto", .factor = 0.8, .splash = 50, .splash_radius = 6, .speed = 55, .turn_rate = 60,
                .range = 150, .flight_object = 12, .flight_size = 0.8, .pitch = 1.5, .kick = 0.05}}}},
    {17, {.id = "harpoon_gun", .title = "Harpoon Gun", .pool = "arrows", .group = "arrows",
     .length = 0.9, .turn = BACKWARD, .grip = {{0.5, 0.25, 0.12}}, .colour = STEEL, .bot = LONG,
     .modes = {{.kind = "projectile", .trigger = "single", .factor = 2, .life = 4, .pellets = 1, .range = 150, .cost = 3,
                .flight_object = 14, .flight_size = 1, .kick = 0.03}}}},
    {18, {.id = "torpedo_launcher", .title = "Torpedo Launcher", .pool = "explosives", .group = "explosives",
     .start = 3, .pickup = 3,
     .length = 1.1, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = BLAST,
     .modes = {{.kind = "homing", .trigger = "single", .damage = 50, .splash = 80, .splash_radius = 7, .speed = 40, .life = 6,
                .turn_rate = 90, .range = 150, .flight_object = 11, .flight_size = 0.9, .kick = 0.05}}}},
    {20, {.id = "flame_thrower", .title = "Flame Thrower", .pool = "energy", .group = "energy",
     .start = 50, .pickup = 50,
     .length = 0.95, .turn = NO_TURN, .grip = GRIP, .colour = FLAME, .bot = {0, 14, 1.2, 0.2},
     .modes = {{.kind = "beam", .trigger = "auto", .factor = 1.2, .interval = 0.08, .range = 16, .kick = 0.01}}}},
    {21, {.id = "razor_wind", .title = "Razor Wind", .pool = "none", .group = "thrown",
     .length = 0.6, .turn = NO_TURN,
     .grip = {{0.5, 0.5, 0.1}}, .colour = STEEL, .bot = MIDDLE,
     .modes = {{.kind = "projectile", .trigger = "single", .attack = "throw", .damage = 55, .speed = 45, .life = 1.5, .turn_rate = 720, .range = 70,
                .bounces = 3, .flight_object = 20, .flight_size = 0.6}}}},
    {22, {.id = "nuke", .title = "Nuke", .pool = "super", .group = "super",
     .length = 1.2,
     .turn = NO_TURN, .grip = GRIP, .colour = {255, 250, 200}, .bot = {20, 120, 1, 0.5},
     .modes = {{.kind = "explosive", .trigger = "charge", .damage = 100, .interval = 2.5, .windup = 1.5, .splash = 200,
                .splash_radius = 16, .speed = 60, .gravity = 0, .life = 4, .range = 200, .flight_size = 1.2, .pitch = 4, .kick = 0.1}}}},
    {23, {.id = "flare_gun", .title = "Flare Gun", .pool = "none", .group = "thrown",
     .length = 0.34, .turn = NO_TURN,
     .grip = {{0.5, 0.35, 0.15}}, .colour = {255, 90, 60}, .bot = {3, 40, 0.3, 0.5},
     .modes = {{.kind = "projectile", .trigger = "single", .damage = 12, .speed = 50, .gravity = 12, .life = 4, .range = 80,
                .flight_size = 0.25, .kick = 0.02}}}},
    {24, {.id = "crossbow", .title = "Crossbow", .pool = "arrows", .group = "arrows",
     .length = 0.9,
     .turn = NO_TURN, .grip = {{0.5, 0.3, 0.3}}, .colour = STEEL, .bot = LONG,
     .modes = {{.kind = "projectile", .trigger = "single", .damage = 45, .speed = 110, .life = 3, .range = 150, .cost = 2,
                .flight_object = 9, .flight_size = 0.7, .kick = 0.02}}}},
    {26, {.id = "assault_rifle", .title = "Assault Rifle", .pool = "bullets", .group = "bullets",
     .start = 50, .pickup = 50,
     .length = 0.95, .turn = NO_TURN, .grip = {{0.5, 0.25, 0.3}}, .holds_view = true, .colour = BRASS, .bot = MIDDLE,
     .modes = {{.kind = "hitscan", .trigger = "auto", .factor = 2, .range = 120, .pitch = 0.7, .kick = 0.02}}}},
    {34, {.id = "raptor_claw", .title = "Raptor Claw", .pool = "none", .group = "melee",
     .length = 0.5, .turn = NO_TURN,
     .grip = {{0.5, 0.6, 0.3}}, .hands = 1U << 5 | 1U << 6, .colour = STEEL, .bot = CLOSE,
     .modes = {{.kind = "melee", .trigger = "auto", .attack = "swing", .damage = 40, .range = 4.5, .kick = 0.03}}}},
};

WeaponRow turok2_weapon_row(const WeaponRow *tuned, const Json *facts)
{
    WeaponRow out = *tuned;
    out.view = (int)json_get_int(facts, "first_person");
    const Json *seconds = json_get(facts, "shot_seconds");
    if (seconds->kind != JSON_NULL && strcmp(out.modes[0].kind, "beam")) {
        NEED(!out.modes[0].interval, "%s: the catalog times the shot, so no row does", out.id);
        out.modes[0].interval = json_number(seconds);
    }
    for (size_t i = 0; i < COUNT(out.modes) && out.modes[i].kind; i++) {
        NEED(!out.modes[i].factor || json_get(facts, "damage")->kind != JSON_NULL,
             "%s: a factor on a damage that is not decoded", out.id);
    }
    return out;
}

static int number_at(Bytes record, size_t at)
{
    unsigned out = be16(record, at);
    return out == 0xFFFF ? -1 : (int)out;
}

/* The record of a first person model. It must name the pickup that the catalog gives the weapon. */
static LaterRecord read_record(const Source *source, int view, int pickup)
{
    for (size_t i = 0; i < COUNT_OF_RECORDS; i++) {
        size_t start = source_place(source, RECORDS - PROGRAM) + i * RECORD;
        Bytes record = cut(source->data, start, start + RECORD);
        if (number_at(record, 4) != view) {
            continue;
        }
        NEED(number_at(record, 10) == pickup, "the weapon of the model %d has another pickup than the catalog gives", view);
        LaterRecord out = {.view = view, .icon = number_at(record, 6), .pickup = number_at(record, 10), .crosshair = number_at(record, 14),
                           .low = -1, .effect = -1, .alt_effect = -1, .found = FOUND,
                           .shift = {be_float(record, 44), be_float(record, 48), be_float(record, 52)}};
        for (size_t k = 0; k < 2; k++) {
            uint32_t at = be32(record, 32 + 4 * k);
            if (!at) {
                continue;
            }
            Bytes ammo = cut(source->data, at - PROGRAM, at - PROGRAM + 8);
            out.alt_effect = out.effect;
            out.effect = be16s(ammo, 4);
            out.cost = 0; /* the stores differ from those of the game, so a row counts its own rounds */
        }
        return out;
    }
    fail("no weapon record names the model %d", view);
}

/* The model of the match weapon that pairs with a story weapon, or -1. */
static int low_of(const Json *weapons, int number)
{
    for (size_t i = 0; i < COUNT(PAIRS); i++) {
        if (PAIRS[i][0] != number) {
            continue;
        }
        const Json *story = weapons->items[number], *match = weapons->items[PAIRS[i][1]];
        NEED(!strcmp(json_get_text(story, "name"), json_get_text(match, "name")), "the weapons %d and %d are no pair", number, PAIRS[i][1]);
        return later_low_model((int)json_get_int(story, "first_person"), (int)json_get_int(match, "first_person"));
    }
    return -1;
}

const WeaponRow *turok2_weapon_at(size_t index) { return index < COUNT(ROWS_OF_THE_GAME) ? &ROWS_OF_THE_GAME[index].row : nullptr; }

void turok2_weapons(Pack *pack, CueFinder find)
{
    LaterArsenal arsenal = later_arsenal(pack, &TUROK2, false);
    arsenal.arms = ARMS;
    arsenal.arm_count = COUNT(ARMS);
    arsenal.splash_scale = normalization_fact(normalization(), "turok2", "combat", "splash_radius_scale");
    WeaponEntries entries = {0};
    const Json *weapons = json_get(turok2_catalog(pack->source->sha256), "weapons");
    for (size_t i = 0; i < COUNT(ROWS_OF_THE_GAME); i++) {
        const NumberedRow *numbered = &ROWS_OF_THE_GAME[i];
        const Json *facts = weapons->items[numbered->number];
        WeaponRow *row = mem(1, sizeof *row);
        *row = turok2_weapon_row(&numbered->row, facts);
        const Json *pickup = json_get(facts, "pickup");
        LaterRecord record = read_record(pack->source, row->view, pickup->kind == JSON_NULL ? -1 : (int)pickup->whole);
        record.low = low_of(weapons, numbered->number);
        Weapon weapon = later_weapon(&arsenal, &record, row);
        PUSH(&entries, weapon_write(pack, &arsenal.pictures, &weapon, find));
    }
    catalog_add_weapons(pack, &entries);
}
