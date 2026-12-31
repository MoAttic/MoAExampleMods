# Arenas

## What a pack holds

A Turok pack of a build with maps holds the arenas that its cartridge made for its own matches. Turok 1 has no matches, so the `turok1`
pack has none of those. Such a build also writes [every level archive](Building.md#every-level-archive) as stored, on which the game
cannot run a match yet.

Each Turok 2 and Turok 3 arena, stored levels included, has a preview picture, `images/<pack>/levels/<arena>.png`, which its entry in
`pack.json` names as `portrait`. The program draws it while it makes the pack: a view of 384 by 216 pixels from the height of a player,
taken from the floor and heading that see the most of the level far off.

## The size of a level

A fighter of Rage Wars is 184.32 units tall, and a unit is 0.02 m. The fighters of the matches of Turok 2 and Turok 3 have the same size,
so their arenas keep 0.02 m a unit. The heights stand in the actor records of the cartridge, and not in the shape of a level.

## The arenas of Turok 2

The pack holds all 19 arenas of the matches, the archives 136 to 154, 13 for Blood Lust and 6 for Frag Tag, under the titles of the menu
of the cartridge. Their unit is 0.02 m: a match starts with a body of the radius and the step of Rage Wars, and every floor that a fighter reaches
has more room over it than his 184.32 units.

- **Starts** are those of the warp table of the cartridge. The seeds add more, until each arena has twelve.
- **Ladders** are faces of the walked mesh with a flag. In an arena they are walls.
- **Lava and acid** do the damage of the cartridge, as a thin layer of liquid. A pit of it with no way out has a kill box.
- **Platforms** stand still where they rest.
- **Textures** come in nine sets, which the player chose on the cartridge. Each arena has one.
- **Rafts** stand in two closed rooms of Fish in a Barrel that are all water. The cartridge has no bots, and the bake refuses an arena with a place that they
  never leave.
- **Teleporters** of Teleportastic and Vulcan's Forge lead nowhere here.
- **Music**: a match names no song, so each arena plays that of a level of the story.

## The catalog of Turok 2

The names of the fighters, the models of the weapons and the time of a shot come from the catalog. The bosses with their phases and weak
points, the joint damage scales and the shared voice lines stand in it, and no pack field holds them.

- No fighter has its own pain or death line in a match. Nine share the pain and the death of the story, 15040 and 15032. The death is that
  of the clips of object 126, the body that the story puts in the place of a dead player. Adon has her own lines, 16113 to 16115.
- None of the 19 match arenas holds a path.
- Seven weapons have no decoded damage: the tranquilizer gun, both charge dart rifles, the story cerebral bore, razor wind, the nuke and
  the flare. The code of the cartridge does it. Their damage in a pack is tuned by hand, like that of every other row without a factor.

## The arenas of Turok 3

The `turok3` pack holds all 25 levels that the cartridge made for its matches, the archives 100 to 124. `TUROK3_ARENAS` lists them. An
arena plays the songs of Chapter 2 of the story. A pool comes from the region planes of a level.

- **Platforms** stand still where they rest, and a wall with the climb mark is a wall.
- **Teleporters** of ten arenas and the **springs** of The Altar, Springboard and The Catwalks do nothing here. A spawn that only one of these
  leads back to is left out of the seeds.
