# Weapons and pickups

## The weapons

A pack holds every weapon that a player of its cartridge carries: 15 of Turok 1, 26 of Turok 2 and 25 of Turok 3. The head of each
`src/games/<game>/weapons.c` names the records that are left out and why. The bow of Turok 1 and its Tek Bow show one model.

`src/core/ammo_pool.c` holds the ammunition pools that the weapons share beside the stores of the game. A pool has the same values in
every pack, since MonkeyWars refuses a pack that says something else of it. A shared pool needs two weapons in each pack that lists it.
The Flame Thrower burns too many rounds for the store of the explosives, so it draws on energy.

The Tek Bows of Turok 1 and 2, their shotguns, the Auto Shotgun and the Shredder have the `second_button` `ammo_swap`: the second mode
draws on `tek_arrows` or `explosive_shells`. The bows of the three games use the trigger `draw`.

### How a body uses a weapon

The field `attack` of a mode groups the weapons of the hand by the move that a fighter makes with them. A row of `weapons.c` names it, and
no code asks for a weapon by its name.

| `attack` | Turok 1 | Turok 2 | Turok 3 |
|---|---|---|---|
| `swing` | Knife | Talon, War Blade, Raptor Claw | Tomahawk, Blade, Claw |
| `stab` | | | Spear |
| `throw` | | Razor Wind, Sunfire Pod | Razor Wind |

A mode of any kind may name `shot`, `swing`, `stab` or `throw`, and a mode that names none is a shot. A melee mode and a boomerang have to
name theirs.

Every fighter has the clips `swing`, `stab` and `throw`. Those of San Andreas are clips of the disc: `BAT_PART`, `knife_3` and
`WEAPON_throw`. The fighters of the cartridges play clips made over the pose in which each holds a gun, since the clips that their packs
take from the source show no such move. A pack with a fighter that lacks one is refused.

A part of a weapon or a pickup that the chip blends is a glTF material with the alpha mode `BLEND`, such as the glowing cracks of the
Sunfire Pod. A level has no blending.

### The script

`scripts/weapons/` is a MoA package: `weapon.moa` with its manifest, its host table and one case. It holds the hands of a weapon: the two
buttons, the modes, the five triggers, the cadence, the magazine and the reload. It follows `code/fighter/arms_trigger.c` of MonkeyWars step
by step. Its numbers come from `weapon.json` by `arms::mode`, so the one script serves the weapons of all three games.

The modules `engine::entity` and `engine::sound` are those of [LevelScripts](LevelScripts.md), since one host offers both.

**No match runs it yet.** A test of MonkeyWars runs the script in the MoA plugin of MoTech beside `arms_trigger.c`, with the same buttons for
every trigger and second button, and both have to do the same in every tick. No pack holds the script, and MonkeyWars still fires each weapon
with its own code. The values and the fuel of the case were traced by hand.

| Part of a weapon | Where it stands |
|---|---|
| Turning model of the menu | `menu_model` and `menu_preview` of `weapon.json` |
| First person model and clips | `high` and `low` of `weapon.json` |
| Ammunition | `ammo` of `weapon.json` and `content.ammo_pools` of `pack.json` |
| Sounds | the owner of the kind `weapon` in `cues.json` |
| Behavior | `weapon.moa` |

## The pickups

`data/<pack>/pickups.json` says how each pickup looks, moves and sounds, and never what it gives. The head of each
`src/games/<game>/pickups.c` names the items that are left out and why. `src/core/pickup.h` explains the form.

- **Two looks.** `base` is the look of the story. `multiplayer` is that of a match, where the cartridge has another one. Turok 1 has no
  matches. Turok 2 has eight weapons and one health for its matches. Turok 3 has a second item for nearly everything.
- **The ids of the game.** Rage Wars numbers its health, powers and feathers as Turok 2 and Turok 3 do, so an id takes the item with its
  number. A size of health that a story lacks shows the largest one that gives no more, or the smallest one. `ammo_bullets`, `ammo_energy`
  and `ammo_explosives` show the small find of a kind, and the alternate id shows the large find. Every other item has an id of its own.
- **Motion.** All three games turn a pickup by 75 degrees a second. None rises, beats or throws a light. In the story of Turok 3 only the
  life force turns.
- **Size.** The games draw a pickup at 0.35 of its model. A unit is 0.04 m in Turok 1 and 0.02 m in the later two.
- **Sounds.** `pickup` is the sound of an item in the program. `respawn` is that of the effect 285 in Turok 2 and the sound 806 in a match
  of Turok 3. Turok 1 and the story of Turok 3 have none, so it is missing there. `announce` is missing in every pack: Turok 2 and
  Turok 3 play a short song from their sequences for a rare find, and a cue of the game is a sample.
- **Pictures.** A HUD picture stands with each item that has one. Turok 1 has none.
