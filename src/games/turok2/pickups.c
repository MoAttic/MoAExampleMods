/* The pickups of the second game.
 *
 * Five tables of the program list its items: the weapons, the rounds, the health, the life force and the powers. The weapons of its matches,
 * the numbers 2113 to 2122, have models of their own. A match brings health of one size alone, the item 1722. Two objects have that number,
 * and the levels place the object 547. A match brings no rounds, so those of the story stand for both.
 *
 * The code at 0x80215884 draws every item with one turn that they all share. An item that comes back starts the effect 285, which has a
 * sound, in the story and in a match.
 *
 * Left out are the items without a model, which are the bow 2003, the nuke 2112, the crossbow 2113, the harpoon gun 2121 of a match and
 * the rounds 2301, 2700, 3000 to 3002 and 3020 to 3027, and the keys and tasks of the levels, which no table lists. */
#include "core/later_pickup.h"
#include "games/games.h"
#include "games/turok2/turok2.h"

enum { PROGRAM = 0x7FFFF400, RETURN_EFFECT = 285, HEALTH = 503, MATCH_HEALTH = 547 };

static const ItemTable TABLES[] = {{0x800B1B30, 24, 31}, {0x800B1E18, 20, 36}, {0x800B20E8, 24, 7}, {0x800B2190, 20, 2}, {0x800B21B8, 16, 15}};

#define ITEM(ID, ROLE, NUMBER, ICON) {.id = ID, .role = ROLE, .items = {{.number = NUMBER, .icon = ICON}}}
#define ITEM_OF_BOTH(ID, ROLE, NUMBER, ICON, MATCH, MATCH_ICON) \
    {.id = ID, .role = ROLE, .items = {{.number = NUMBER, .icon = ICON}, {.number = MATCH, .icon = MATCH_ICON}}}
#define ITEM_OF_A_MATCH(ID, ROLE, NUMBER, ICON) {.id = ID, .role = ROLE, .items = {{0}, {.number = NUMBER, .icon = ICON}}}
#define HEALTH_OF_BOTH(ID) \
    {.id = ID, .role = "health", .items = {{.number = 1702, .icon = HEALTH}, {.number = 1722, .icon = HEALTH, .object = MATCH_HEALTH}}}

static const PickupRow ROWS_OF_THE_GAME[] = {
    /* The story has 2, 10, full and 100 over full. A size that it lacks shows the largest one that gives no more. */
    ITEM("health_2", "health", 1701, HEALTH),
    ITEM("health_10", "health", 1702, HEALTH),
    ITEM("health_10_alternate", "health", 1702, HEALTH),
    HEALTH_OF_BOTH("health_15"),
    HEALTH_OF_BOTH("health_25"),
    HEALTH_OF_BOTH("health_50"),
    ITEM("health_full", "health", 1703, HEALTH),
    ITEM("health_ultra", "health", 1704, HEALTH),
    ITEM("life_force_1", "powerup", 1705, 501),
    ITEM("life_force_10", "powerup", 1706, 501),
    ITEM("invincibility", "powerup", 1800, 0),
    ITEM("plane_walker", "powerup", 1801, 0),
    ITEM("flashlight", "powerup", 1802, 0),
    ITEM("breath_of_life", "powerup", 4380, 2040),
    ITEM("eye_of_truth", "powerup", 4381, 2042),
    ITEM("leap_of_faith", "powerup", 4382, 2041),
    ITEM("whispers", "powerup", 4383, 2043),
    ITEM("heart_of_fire", "powerup", 4384, 2044),
    ITEM("feather_blue", "key", 4400, 2063),
    ITEM("feather_grey", "key", 4401, 2064),
    ITEM("feather_brown", "key", 4402, 2061),
    ITEM("feather_purple", "key", 4403, 2060),
    ITEM("feather_red", "key", 4404, 2062),
    ITEM("nuke_part", "key", 4500, 2080),
    /* The small find of a kind, and as the alternate one the large find. */
    ITEM("ammo_bullets", "ammo", 2500, 202),
    ITEM("ammo_bullets_alternate", "ammo", 2504, 202),
    ITEM("ammo_energy", "ammo", 2600, 208),
    ITEM("ammo_energy_alternate", "ammo", 2601, 208),
    ITEM("ammo_explosives", "ammo", 2703, 212),
    ITEM("ammo_explosives_alternate", "ammo", 2704, 212),
    ITEM("ammo_arrows", "ammo", 2200, 200),
    ITEM("ammo_arrows_quiver", "ammo", 2201, 200),
    ITEM("ammo_tek_arrows", "ammo", 2202, 201),
    ITEM("ammo_tek_arrows_quiver", "ammo", 2203, 201),
    ITEM("ammo_tranquilizer_dart", "ammo", 2300, 204),
    ITEM("ammo_charge_darts", "ammo", 2400, 205),
    ITEM("ammo_charge_darts_pack", "ammo", 2401, 205),
    ITEM("ammo_shells", "ammo", 2501, 206),
    ITEM("ammo_shells_box", "ammo", 2502, 206),
    ITEM("ammo_explosive_shells", "ammo", 2503, 207),
    ITEM("ammo_bores", "ammo", 2701, 210),
    ITEM("ammo_pfm_mine", "ammo", 2702, 211),
    ITEM("ammo_scorpion_missiles", "ammo", 2705, 213),
    ITEM("ammo_spears", "ammo", 2800, 214),
    ITEM("ammo_torpedo", "ammo", 2801, 215),
    ITEM("ammo_flame_tank", "ammo", 3010, 219),
    ITEM("ammo_nukes", "ammo", 3011, 220),
    ITEM_OF_BOTH("weapon_cerebral_bore", "weapon", 2014, 163, 2118, 185),
    ITEM("weapon_pfm_mine", "weapon", 2015, 164),
    ITEM("weapon_war_blade", "weapon", 2001, 150),
    ITEM("weapon_tek_bow", "weapon", 2002, 152),
    ITEM("weapon_pistol", "weapon", 2004, 153),
    ITEM("weapon_mag_60", "weapon", 2005, 154),
    ITEM("weapon_tranquilizer", "weapon", 2006, 155),
    ITEM_OF_BOTH("weapon_charge_dart_rifle", "weapon", 2007, 156, 2114, 181),
    ITEM("weapon_shotgun", "weapon", 2008, 157),
    ITEM("weapon_shredder", "weapon", 2009, 158),
    ITEM_OF_BOTH("weapon_plasma_rifle", "weapon", 2010, 159, 2117, 184),
    ITEM_OF_BOTH("weapon_firestorm_cannon", "weapon", 2011, 160, 2115, 182),
    ITEM("weapon_sunfire_pod", "weapon", 2012, 161),
    ITEM_OF_BOTH("weapon_grenade_launcher", "weapon", 2016, 165, 2119, 186),
    ITEM_OF_BOTH("weapon_scorpion_launcher", "weapon", 2017, 166, 2120, 187),
    ITEM("weapon_harpoon_gun", "weapon", 2100, 168),
    ITEM_OF_BOTH("weapon_torpedo_launcher", "weapon", 2101, 169, 2122, 189),
    ITEM("weapon_flame_thrower", "weapon", 2110, 170),
    ITEM("weapon_razor_wind", "weapon", 2111, 171),
    ITEM_OF_A_MATCH("weapon_assault_rifle", "weapon", 2116, 183),
};

static bool turns(int, bool) { return true; }

const PickupRow *turok2_pickup_at(size_t index) { return index < COUNT(ROWS_OF_THE_GAME) ? &ROWS_OF_THE_GAME[index] : nullptr; }

void turok2_pickups(Pack *pack, CueFinder find)
{
    LaterArsenal arsenal = later_arsenal(pack, &TUROK2, false);
    int back = later_effect_sound(&arsenal, RETURN_EFFECT);
    NEED(back > 0, "the effect %d of an item that comes back has no sound", RETURN_EFFECT);
    const ItemRules rules = {.program = PROGRAM, .tables = TABLES, .table_count = COUNT(TABLES), .turns = turns, .back = {back, back}};
    later_pickups(&arsenal, &rules, ROWS_OF_THE_GAME, COUNT(ROWS_OF_THE_GAME), find);
}
