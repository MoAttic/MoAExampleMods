/* The pickups of the first game.
 *
 * The program numbers them 400 to 456, and the number is that of the model. The code at 0x80091664 takes one, and it holds what each gives
 * and which sound it plays, so a row here names the sound. The code at 0x8001F9D4 draws each of them with one turn that they all share. It
 * does not swap the y and z of the model as the later games do, so these models are y up. No sound is played when one comes back. The cartridge has no matches and no HUD picture of a pickup.
 *
 * Left out are the numbers 401, 435 and 448, which have no model, and 440 to 446 and 449, the keys of its levels. */
#include "games/games.h"
#include "games/turok1/turok1.h"

typedef struct {
    PickupRow row;
    int taken;
} Row;

enum { HEALTH = 206, POWER = 389, BULLETS = 386, SHELLS = 387, CELLS = 388, GRENADES = 390, ARROWS = 391, ROCKETS = 392 };

#define ITEM(ID, ROLE, NUMBER, SOUND) {{.id = ID, .role = ROLE, .items = {{.number = NUMBER}}}, SOUND}

static const Row ROWS_OF_THE_GAME[] = {
    /* The story has 2, 25, full and 100 over full. A size that it lacks shows the largest one that gives no more. */
    ITEM("health_2", "health", 400, HEALTH),
    ITEM("health_10", "health", 400, HEALTH),
    ITEM("health_10_alternate", "health", 400, HEALTH),
    ITEM("health_15", "health", 400, HEALTH),
    ITEM("health_25", "health", 402, HEALTH),
    ITEM("health_50", "health", 402, HEALTH),
    ITEM("health_full", "health", 403, HEALTH),
    ITEM("health_ultra", "health", 404, HEALTH),
    ITEM("health_limit_5", "health", 405, POWER),
    ITEM("life_force_1", "powerup", 438, HEALTH),
    ITEM("life_force_10", "powerup", 439, HEALTH),
    ITEM("invincibility", "powerup", 407, POWER),
    ITEM("backpack", "powerup", 406, POWER),
    ITEM("armor_tek", "armor", 437, HEALTH),
    /* The small find of a kind, and as the alternate one the large find. */
    ITEM("ammo_bullets", "ammo", 423, BULLETS),
    ITEM("ammo_bullets_alternate", "ammo", 424, BULLETS),
    ITEM("ammo_energy", "ammo", 432, CELLS),
    ITEM("ammo_energy_alternate", "ammo", 433, CELLS),
    ITEM("ammo_explosives", "ammo", 430, GRENADES),
    ITEM("ammo_explosives_alternate", "ammo", 431, GRENADES),
    ITEM("ammo_arrows_30", "ammo", 420, ARROWS),
    ITEM("ammo_tek_arrows_5", "ammo", 421, ARROWS),
    ITEM("ammo_tek_arrows_15", "ammo", 422, ARROWS),
    ITEM("ammo_shells", "ammo", 425, SHELLS),
    ITEM("ammo_shells_box", "ammo", 426, SHELLS),
    ITEM("ammo_explosive_shells", "ammo", 427, SHELLS),
    ITEM("ammo_explosive_shells_box", "ammo", 428, SHELLS),
    ITEM("ammo_minigun", "ammo", 429, BULLETS),
    ITEM("ammo_rockets", "ammo", 434, ROCKETS),
    ITEM("ammo_fusion_charge", "ammo", 436, CELLS),
    ITEM("weapon_pistol", "weapon", 409, BULLETS),
    ITEM("weapon_assault_rifle", "weapon", 410, BULLETS),
    ITEM("weapon_shotgun", "weapon", 411, SHELLS),
    ITEM("weapon_auto_shotgun", "weapon", 412, SHELLS),
    ITEM("weapon_minigun", "weapon", 413, BULLETS),
    ITEM("weapon_grenade_launcher", "weapon", 414, GRENADES),
    ITEM("weapon_pulse_rifle", "weapon", 415, CELLS),
    ITEM("weapon_alien_weapon", "weapon", 416, CELLS),
    ITEM("weapon_quad_rocket_launcher", "weapon", 417, ROCKETS),
    ITEM("weapon_shockwave", "weapon", 418, CELLS),
    ITEM("weapon_fusion_cannon", "weapon", 419, CELLS),
    ITEM("chronoscepter_part_1", "key", 447, BULLETS),
    ITEM("chronoscepter_part_2", "key", 450, BULLETS),
    ITEM("chronoscepter_part_3", "key", 451, BULLETS),
    ITEM("chronoscepter_part_4", "key", 452, BULLETS),
    ITEM("chronoscepter_part_5", "key", 453, BULLETS),
    ITEM("chronoscepter_part_6", "key", 454, BULLETS),
    ITEM("chronoscepter_part_7", "key", 455, BULLETS),
    ITEM("chronoscepter_part_8", "key", 456, BULLETS),
};

/* A model with y up from one that was read as z up. The source world is left handed, so its z turns over and a face turns round. */
void turok1_stand(WeaponMesh *still)
{
    for (size_t i = 0; i < still->batches.count; i++) {
        Batch *batch = &still->batches.items[i];
        for (size_t k = 0; k < batch->corner_count; k++) {
            Corner *corner = &batch->corners[k];
            corner->position = (Vec){{corner->position.v[0], -corner->position.v[2], -corner->position.v[1]}};
            corner->normal = (Vec){{corner->normal.v[0], -corner->normal.v[2], -corner->normal.v[1]}};
        }
        for (size_t k = 0; k < batch->faces.count; k++) {
            int *corners = batch->faces.items[k].corner, last = corners[2];
            corners[2] = corners[1];
            corners[1] = last;
        }
    }
}

const PickupRow *turok1_pickup_at(size_t index) { return index < COUNT(ROWS_OF_THE_GAME) ? &ROWS_OF_THE_GAME[index].row : nullptr; }

void turok1_pickups(Pack *pack, CueFinder find)
{
    Turok1Arsenal arsenal = turok1_arsenal(pack);
    Pickups pickups = {0};
    Json *sources = json_list();
    for (size_t i = 0; i < COUNT(ROWS_OF_THE_GAME); i++) {
        const Row *row = &ROWS_OF_THE_GAME[i];
        int number = row->row.items[PICKUP_STORY].number;
        size_t object = turok1_object(&arsenal, number);
        Json *own = json_list();
        WeaponMesh mesh = turok1_still(&arsenal, text("pickup_%04zu", object), number, TUROK1_METRES * PICKUP_SCALE, own);
        turok1_stand(&mesh);
        PickupLook look = {.model = pickup_model(pack, &arsenal.pictures, &mesh, object, own), .spin = PICKUP_SPIN, .taken = row->taken};
        json_push_once(sources, own->items[0]);
        PUSH(&pickups, (Pickup){row->row.id, row->row.role, {look}});
    }
    pickups_write(pack, &pickups, find, sources);
}
