# MonkeyWarsModInstaller

Private. Makes additive MonkeyWars packs from a ROM or disc that the user owns.

1. **Extract** the game's own data on the user's machine.
2. **Convert** it to plain MoTech pack files.
3. **Apply** the overlays of this repository on top.

No game content is ever tracked here: no mesh, texture, sound, geometry, clip or slice of a ROM or disc.
Only code, schemas and authored overlays are.

```sh
monkeywars-modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]
```

The packs are `turok1`, `turok2`, `turok3` and `gtasa`. Without `--user` the program finds the user folder itself.
The program is one file, with the schemas and overlays inside it.

An imported level gets its light while its own pack is made. `--jobs <number>` limits the threads of that bake.

The pack goes to `packs/<id>/` in the user folder, as `<id>.rompack`. The install is refused while that folder holds `<id>.modpak`.

## Layout

- `src/core/`: readers, writers, the pack with its manifest, and overlay apply. It names no game.
- `src/disc/`, `src/ps2/`: disc images with their codecs, and the forms of the console.
- `src/games/<game>/`: one converter each, which uses no other game.
- `src/games/ragewars/`: no converter. It reads the pack of the game and bakes the light of its levels.
- `profiles/ragewars/`: the light profile of each level: its lamps, how fine the bake is and how it shall look.
- `overlays/<pack>/`: `overlay.json` lists each overlay with its digest and the digest of its base. A seeded overlay names
  source placements by number, so no extracted coordinate is tracked.
- `schemas/`: one schema for each JSON file. A file that no schema covers is refused.
- `bake/`: the light bake and the navmesh bake of the author. The navmesh bake alone needs C++, for Recast.
- `tools/`: the content gate, which the tests run.

## Build

```sh
CC=clang-23 cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`-DMODINSTALLER_BAKE=ON` adds `lightbake` and `navbake`. The tests build all their input in code.

## New light for the Rage Wars levels

`lightbake` is for the author alone. It bakes every level that has a profile, from the pack that the game made of the cartridge:

```sh
lightbake images <ragewars-light.pk3> <number of threads> <us-rev1.pk3>
lightbake tiles <archive> <number of threads> <us-rev1.pk3> <its light> <de.pk3> <its light> <eu.pk3> <its light>
```

`images` bakes the pack that the game mounts. `tiles` packs finished bakes, without a loss, into the files that MonkeyWars tracks in
`code/assets/light`. Its ROM import turns them back into the same pack. They hold the room colours of the cartridge, and no wall and no
picture. `src/core/light_tiles.h` describes the form.

## A new navmesh

A navmesh belongs to one `collision.bin`. After a change of the ground, make the pack, bake it and list the new digests:

```sh
navbake <pack file> <arena> <seeds.json> <navmesh.bin>
```

The bake refuses a start with no way to another one, water with no way out, and a fall that nobody comes back from. A ladder of the
level is a way out, so a pit with a ladder needs no kill box.

## The size of a level

A fighter of Rage Wars is 184.32 units tall, and a unit is 0.02 m. A converter names the metres of a unit of its own game, so that the
body that a level was built for becomes that fighter. The heights stand in the actor records of the cartridge, and not in the shape of a
level: Turok 3 builds its story for a hero of 114.688 units and its matches for fighters of 184.32.

## The arenas of Turok 2

The pack holds the Port of Adia and all 19 arenas of the matches, 13 for Blood Lust and 6 for Frag Tag, under the titles of the menu of the
cartridge. Their unit is 0.02 m: a match starts with a body of the radius and the step of Rage Wars, and every floor that a fighter reaches
has more room over it than his 184.32 units.

- **Starts** are those of the warp table of the cartridge. The seeds add more, until each arena has twelve.
- **Ladders** are faces of the walked mesh with a flag. One that a bot can take stands in `ladders` too.
- **Lava and acid** do the damage of the cartridge, as a thin layer of liquid. A pit of it with no way out has a kill box.
- **Platforms** that rise or slide between two floors are lifts.
- **Textures** come in nine sets, which the player chose on the cartridge. Each arena has one.
- **Extras** stand in `src/games/turok2/turok2.c`: ladders out of places that only a long fall or a swim leaves, and two rafts. The cartridge
  has no bots, and the bake refuses an arena with a place that they never leave.
- **Teleporters** are not converted. Two arenas have a pair each.
- **Music**: a match names no song, so each arena plays that of a level of the story.

## The arenas of Turok 3

The `turok3` pack holds the Silo of the story, all 25 levels that the cartridge made for its matches, the archives 100 to 124, and 25
levels of the story, five of each chapter. The name of a match level starts with `DM-`, and that alone says which size it has.
`TUROK3_ARENAS` lists them. A story level too large for a match has a cut: a box in level metres, closed by walls that are not drawn. An
arena plays the songs of its chapter, and a match level those of Chapter 2. A platform that slides stands still. A pool comes from the region planes of
a level, and a ladder from the climb mark of its walls. Two things of the cartridge have no place in an arena of the game yet: a teleporter
and a plate that throws a fighter. A spawn that only one of them leads back to is left out of the seeds, and both shafts of Jump For It have
a lift instead.

## Rules for a converter

- Take every byte range through `SOURCE_SPAN`, so the manifest shows where each file came from.
- Name the SHA-256 of each source that the converter was proved on. Any other source is refused.
- Every path is folder, pack id, then the file.
- Write no time, host, user or folder name. Two runs must give the same pack.
- Write each cartridge sample at 22050 Hz, the rate of its synthesizer, and give each song its measured gain.
- Refuse any surprise with `NEED`. Never guess and never fall back.
