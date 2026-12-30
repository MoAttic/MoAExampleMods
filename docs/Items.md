# Weapons and pickups

## The weapons

A pack holds every weapon that a player of its cartridge carries: 15 of Turok 1, 26 of Turok 2 and 25 of Turok 3. The head of each
`src/games/<game>/weapons.c` names the records that are left out and why. The bow of Turok 1 and its Tek Bow show one model.

`src/core/ammo_pool.c` holds the ammunition pools that the weapons share beside the stores of the game. A pool has the same values in
every pack, since MonkeyWars refuses a pack that says something else of it. A shared pool needs two weapons in each pack that lists it.
The Flame Thrower burns too many rounds for the store of the explosives, so it draws on energy.

A part of a weapon or a pickup that the chip blends is a glTF material with the alpha mode `BLEND`, such as the glowing cracks of the
Sunfire Pod. A level has no blending.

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
