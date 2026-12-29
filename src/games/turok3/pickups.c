/* The pickups of the third game.
 *
 * Six tables of the program list its items: the weapons, the rounds, the parts that change a weapon, the health, the life force and the
 * powers. A weapon stands in its table twice, once for the story and once for a match, and so do the rounds, the health and the powers.
 *
 * The code at 0x8023CA3C turns the life force everywhere, and the other items in a match alone. In the story they lie as their level puts
 * them. A flag never turns. The code at 0x802ADF64 plays the sound 806 as an item comes back in a match, and none in the story.
 *
 * The cartridge has no energy cells. Its arrows stand for them, for the bows of the pack draw on energy when their own pool is empty.
 *
 * The items 1800 and 1808 to 1810 of the story show a box with their name on it, which no level places. So the powers of a match stand
 * for both.
 *
 * Left out are those boxes, the bow 2005 of the story and the life force 1706, which have no model, the part 2300 without a name, the item 3032, which
 * the code replaces by a random one before it is seen, and the keys and tasks of the levels. */
#include "core/later_pickup.h"
#include "games/games.h"
#include "games/turok3/turok3.h"

enum { PROGRAM = 0x7FFFF400, RETURN = 806, HEALTH = 529 };

static const ItemTable TABLES[] = {{0x800FFEA0, 28, 15}, {0x80100044, 24, 15}, {0x801001AC, 20, 7},
                                   {0x80100238, 24, 7},  {0x801002E0, 20, 2},  {0x80100308, 16, 13}};

#define ITEM(ID, ROLE, NUMBER, ICON) {.id = ID, .role = ROLE, .items = {{.number = NUMBER, .icon = ICON}}}
#define PART(ID, ROLE, NUMBER, OBJECT) {.id = ID, .role = ROLE, .items = {{.number = NUMBER, .object = OBJECT}}}
#define ITEM_OF_BOTH(ID, ROLE, NUMBER, MATCH, ICON) \
    {.id = ID, .role = ROLE, .items = {{.number = NUMBER, .icon = ICON}, {.number = MATCH, .icon = ICON}}}
#define ITEM_OF_A_MATCH(ID, ROLE, NUMBER, ICON) {.id = ID, .role = ROLE, .items = {{0}, {.number = NUMBER, .icon = ICON}}}

static const PickupRow ROWS_OF_THE_GAME[] = {
    /* The story and a match have 10, 20, full and 100 over full. A size that they lack shows the largest one that gives no more, or the
     * smallest one. The match health 1721, 1722 and 1723 has the numbers of 15, 25 and 50 in Rage Wars and stands for them. */
    ITEM("health_2", "health", 1701, HEALTH),
    ITEM_OF_BOTH("health_10", "health", 1701, 1721, HEALTH),
    ITEM_OF_BOTH("health_10_alternate", "health", 1701, 1721, HEALTH),
    ITEM_OF_BOTH("health_15", "health", 1701, 1721, HEALTH),
    ITEM_OF_BOTH("health_25", "health", 1702, 1722, HEALTH),
    ITEM_OF_BOTH("health_50", "health", 1702, 1723, HEALTH),
    ITEM_OF_BOTH("health_full", "health", 1703, 1723, HEALTH),
    ITEM_OF_BOTH("health_ultra", "health", 1704, 1724, HEALTH),
    ITEM("life_force_1", "powerup", 1705, 501),
    ITEM_OF_A_MATCH("invincibility", "powerup", 3037, 534),
    ITEM("infrared_goggles", "powerup", 1807, 2045),
    ITEM_OF_A_MATCH("berserk", "powerup", 3035, 535),
    ITEM_OF_A_MATCH("cloaking", "powerup", 3036, 533),
    ITEM_OF_A_MATCH("flag", "flag", 3031, 0),
    ITEM_OF_A_MATCH("flag_other_team", "flag", 3034, 0),
    ITEM_OF_A_MATCH("golden_arrow", "flag", 3033, 512),
    PART("psg_part_1", "key", 1811, 2284),
    PART("psg_part_2", "key", 1811, 2285),
    PART("psg_part_3", "key", 1811, 2286),
    PART("psg_part_4", "key", 1811, 2287),
    PART("psg_part_5", "key", 1811, 2288),
    ITEM_OF_BOTH("ammo_bullets", "ammo", 2200, 2251, 531),
    ITEM_OF_BOTH("ammo_bullets_alternate", "ammo", 2203, 2252, 538),
    ITEM_OF_BOTH("ammo_energy", "ammo", 2206, 2250, 530),
    ITEM_OF_BOTH("ammo_energy_alternate", "ammo", 2206, 2250, 530),
    ITEM_OF_BOTH("ammo_explosives", "ammo", 2211, 2254, 532),
    ITEM_OF_BOTH("ammo_explosives_alternate", "ammo", 2212, 2254, 532),
    ITEM_OF_BOTH("ammo_arrows", "ammo", 2206, 2250, 530),
    ITEM("ammo_bullets_box", "ammo", 2201, 531),
    ITEM_OF_BOTH("ammo_rifle_bullets", "ammo", 2202, 2252, 538),
    ITEM("ammo_rifle_bullets_box", "ammo", 2203, 538),
    ITEM_OF_BOTH("ammo_shells", "ammo", 2204, 2253, 536),
    ITEM("ammo_shells_box", "ammo", 2205, 536),
    ITEM_OF_A_MATCH("ammo_bores", "ammo", 2255, 537),
    ITEM_OF_BOTH("weapon_cerebral_bore", "weapon", 2026, 2107, 176),
    ITEM_OF_A_MATCH("weapon_bow", "weapon", 2101, 154),
    ITEM_OF_BOTH("weapon_pistol", "weapon", 2008, 2102, 157),
    ITEM_OF_BOTH("weapon_assault_rifle", "weapon", 2011, 2103, 160),
    ITEM_OF_BOTH("weapon_shotgun", "weapon", 2014, 2104, 163),
    ITEM_OF_BOTH("weapon_grenade_launcher", "weapon", 2017, 2105, 166),
    ITEM_OF_BOTH("weapon_vampire_gun", "weapon", 2020, 2106, 169),
    ITEM("weapon_energy_grapple", "weapon", 2024, 174),
    /* Each weapon has two ways to change, with a part for each. */
    PART("weapon_part_bow_1", "weapon", 2301, 2269),
    PART("weapon_part_bow_2", "weapon", 2301, 2278),
    PART("weapon_part_pistol_1", "weapon", 2302, 2272),
    PART("weapon_part_pistol_2", "weapon", 2302, 2276),
    PART("weapon_part_assault_rifle_1", "weapon", 2303, 2273),
    PART("weapon_part_assault_rifle_2", "weapon", 2303, 2275),
    PART("weapon_part_shotgun_1", "weapon", 2304, 2268),
    PART("weapon_part_shotgun_2", "weapon", 2304, 2280),
    PART("weapon_part_grenade_launcher_1", "weapon", 2305, 2270),
    PART("weapon_part_grenade_launcher_2", "weapon", 2305, 2277),
    PART("weapon_part_cerebral_bore_1", "weapon", 2306, 2274),
    PART("weapon_part_cerebral_bore_2", "weapon", 2306, 2279),
};

bool turok3_turns(int number, bool match)
{
    static const struct {
        int first, last;
    } spans[] = {{1720, 1724}, {2100, 2120}, {2250, 2255}, {3035, 3037}};
    bool out = number == 1705 || number == 1706;
    for (size_t i = 0; match && i < COUNT(spans); i++) {
        out = out || (number >= spans[i].first && number <= spans[i].last);
    }
    return out;
}

const PickupRow *turok3_pickup_at(size_t index) { return index < COUNT(ROWS_OF_THE_GAME) ? &ROWS_OF_THE_GAME[index] : nullptr; }

void turok3_pickups(Pack *pack, CueFinder find)
{
    LaterArsenal arsenal = later_arsenal(pack, &TUROK3, true);
    const ItemRules rules = {.program = PROGRAM, .tables = TABLES, .table_count = COUNT(TABLES), .turns = turok3_turns, .back = {0, RETURN}};
    later_pickups(&arsenal, &rules, ROWS_OF_THE_GAME, COUNT(ROWS_OF_THE_GAME), find);
}
