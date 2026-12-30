# MoAExampleMods

Brings the characters of your own ROM or disc into [MonkeyWars](https://github.com/MoAttic/MonkeyWars) 1.1. Its program `modinstaller` runs
on Linux and Windows and makes each pack on your machine:

1. **Extract** the game's own data from the image that you own.
2. **Convert** it to plain MoTech pack files.
3. **Apply** the overlays of this repository on top.

No game content is ever tracked here: no mesh, texture, sound, geometry, clip or slice of a ROM or disc.
Only code, schemas and authored overlays are.

## Install

Take the archive of your system and `SHA256SUMS` from the [releases](https://github.com/MoAttic/MoAExampleMods/releases).

| System | Archive | Program |
|---|---|---|
| Linux x86_64 | `modinstaller-<version>-linux-x86_64.tar.gz` | `modinstaller` |
| Windows x64 | `modinstaller-<version>-windows-x64.zip` | `modinstaller.exe` |

1. Check the archive on Linux with `sha256sum --ignore-missing -c SHA256SUMS`, or on Windows with `Get-FileHash <archive>`.
2. Unpack it into any folder. The program needs no setup.
3. Start MonkeyWars once, so that it makes its user folder.
4. Start `modinstaller`.

The Linux program is built on Debian 13 and needs its glibc 2.41 or a newer one.

One release of each game is recognized. The digest of a cartridge is that of its `z64` image, and the program turns `n64` and `v64` into it.
The digest of the disc is that of the `chd` file.

| Pack | Game | SHA-256 |
|---|---|---|
| `turok1` | Turok: Dinosaur Hunter | `0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44` |
| `turok2` | Turok 2 | `9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b` |
| `turok3` | Turok 3 | `26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706` |
| `gtasa` | San Andreas for PlayStation 2 | `3327c6ac90120448e3514f00f54234dfa0232a557b147a79be602d87076784b7` |

## The wizard

Start `modinstaller` without an argument, or with a double click.

1. **Choose ROMs.** Add your cartridge images (`z64`, `n64`, `v64`, or one of them in a `zip`) and your disc image (`chd`). Each file that
   the program recognizes turns green and lists the characters that come from it. The SHA-256 of the image decides, never the name of the file.
2. **Choose Destination.** The wizard lists every MonkeyWars that it finds, portable or installed. `Browse` takes the folder of any other one.
3. **Install.** Each recognized ROM becomes one pack in the user folder of that MonkeyWars. A ROM that fails leaves the others in place.

| MonkeyWars | Its user folder |
|---|---|
| Portable: `portable.txt` beside the program | `user/` beside the program |
| Installed on Linux | `$XDG_DATA_HOME/monkeywars`, or `~/.local/share/monkeywars` |
| Installed on Windows | `%APPDATA%\monkeywars` |

A portable game is looked for beside `modinstaller`, one folder above it and where the setup of MonkeyWars puts its program. The game makes
its user folder as it starts for the first time, so start it once before.

`src/install/wizard.c` holds the steps and `view.c` draws them as one list of shapes, which `window_linux.c` and `window_windows.c` paint.

## The command line

```sh
modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]
```

On Linux and on Windows:

```sh
./modinstaller --pack turok2 --source ~/roms/turok2.z64
```

```bat
modinstaller.exe --pack turok2 --source C:\ROMs\turok2.z64 --user %APPDATA%\monkeywars
```

`--help` lists the arguments and `--version` prints the version. The exit code is 0 for an installed pack, 1 for a refusal and 2 for a wrong
argument.

The packs are `turok1`, `turok2`, `turok3` and `gtasa`. Without `--user` the program takes the one MonkeyWars of the machine, and refuses
when there are more. The program is one file, with the schemas and overlays inside it.

The pack goes to `packs/<id>/` in the user folder, as `<id>.rompack`. The install is refused while that folder holds `<id>.modpak`.

## Layout

- `src/install/`: the wizard, the search for ROMs and for MonkeyWars, and the command line.
- `src/core/`: readers, writers, the pack with its manifest, and overlay apply. It names no game.
- `src/disc/`, `src/ps2/`: disc images with their codecs, and the forms of the console.
- `src/games/<game>/`: one converter each, which uses no other game.
- `catalogs/`: the facts of a decomp catalog that a converter reads. It holds no coordinate. `turok2.json` (`modinstaller.turok2-catalog/1`)
  is an extract of the catalog of a Turok 2 decomp, and no other schema is read.
- `src/games/ragewars/`: no converter. It reads the pack of the game and bakes the light of its levels.
- `profiles/ragewars/`: the light profile of each level: its lamps, how fine the bake is and how it shall look.
- `overlays/<pack>/`: `overlay.json` lists each overlay with its digest and the digest of its base. A seeded overlay names
  source placements by number, so no extracted coordinate is tracked.
- `schemas/`: one schema for each JSON file, named by the text of its field `schema`: `motech.rig/1` stands in
  `motech.rig.1.schema.json`. `motech.*` is what the game reads and `modinstaller.*` stays in here. A JSON file of a pack is
  named after its schema, but for `pickups.json` with its `motech.pickup/1`. One that no schema covers is refused.
- `bake/`: the light bake and the navmesh bake of the author. The navmesh bake alone needs C++, for Recast.
- `tools/`: the content gate, which the tests run.
- `parity/`: the cases of `cakeunbake parity`, one file each, and `packfacts`, the program that says what a pack holds.

## Every level archive

A build with `-DMODINSTALLER_MAPS=ON` also holds every level archive of a Turok cartridge as it is stored, as the arenas `a000`
and on. `data/<id>/levels.json` names each archive as an arena or with the reason of its refusal, and the scale of its units. A
default build holds none of them.

These arenas have no spawns and no navmesh, which the game needs to run a match on them. Their `level.json` holds the light of the
cartridge in `lighting`. MonkeyWars refuses that member until its arena reader takes it.

An imported level gets its light while its own pack is made. `--jobs <number>` limits the threads of that bake, and only a build with maps
takes it.

## Build

The build needs CMake 3.25, a C23 compiler such as GCC 14 or Clang 23, and git. CMake fetches
[Shimmy](https://github.com/MoAttic/Shimmy) at one pinned commit.

On Linux the wizard also needs the headers of Wayland, xkbcommon, FreeType, Fontconfig, X11 and D-Bus. On Debian 13:

```sh
sudo apt-get install git ca-certificates cmake make gcc libc6-dev pkgconf libwayland-dev libwayland-bin wayland-protocols \
    libxkbcommon-dev libfreetype-dev libfontconfig-dev libx11-dev libdbus-1-dev
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The Windows program is built on Linux with MinGW-w64, from the Debian package `gcc-mingw-w64-x86-64-posix`:

```sh
cmake -S . -B build-windows -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc-posix -DCMAKE_EXE_LINKER_FLAGS=-static -DBUILD_TESTING=OFF
cmake --build build-windows --parallel --target modinstaller
```

`CC=gcc ci/build` runs what CI runs: a default build and one with items and maps, each with the unit tests and the content gate.

A default build makes packs with characters alone, with their sounds and clips. `-DMODINSTALLER_ITEMS=ON` also makes the weapons and the pickup
looks, and what the sections below say of those holds for such a build alone.
The `gtasa` pack holds Carl Johnson, Big Smoke and the bike on which Carl Johnson leaves character select. `select_exit.json` of a fighter
(`motech.select-exit/1`) names that move, the prop and the way. `-DMODINSTALLER_MAPS=ON` also makes the maps.
What the sections below say of arenas holds for such a build alone. `-DMODINSTALLER_VERSION=<version>` sets what `--version` prints.

`.github/workflows/release.yml` runs on GitHub alone, for a `v1.0.<patch>` tag or by hand. It builds Linux x86_64 and Windows x64 with
characters alone and publishes both archives with `SHA256SUMS`. Each archive holds the program and the licenses. A push to `main` publishes
nothing.

`-DMODINSTALLER_BAKE=ON` adds `lightbake` and `navbake`. The tests build all their input in code.

## Check a pack against the cartridge

[`cakeunbake parity`](https://github.com/MoAttic/CakeUnbake/blob/main/docs/PortParity.md) holds a pack to the decomp and to the cartridge
in an emulator. `parity/turok2-teleportastic.toml` compares the starts, textures and light of one arena in about three minutes. It
needs CakeUnbake with its N64 plugin and a pack of a build with `-DMODINSTALLER_MAPS=ON`.

```sh
cakeunbake parity parity/turok2-teleportastic.toml --out <empty folder> --input rom=<ROM> --input decomp=<checkout of the Turok 2 decomp> \
    --input core=<mupen64plus_next_libretro.so> --input packfacts=build/packfacts --input pack=<rompack>
```

The exit code is 0 only when every fact matches. The report holds pictures of the game, so it stays out of this repository.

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

A navmesh belongs to one `collision.bin`, and the installer refuses one of other ground. After a change of the ground, write the converted
files alone, bake each arena that changed into its overlay, and list the new digests. Build with `-DMODINSTALLER_MAPS=ON`:

```sh
groundpack make <pack> <your ROM> <pack file>
navbake <pack file> <arena> <seeds.json> <navmesh.bin>
groundpack list <pack file> overlays/<pack>/overlay.json
```

Build the installer again after that, for it holds the overlays inside.

The bake refuses a start with no way to another one, water with no way out, and a fall that nobody comes back from.

An arena of MonkeyWars has no moving part and nothing to climb. A `level.json` with `lifts`, `ladders`, `teleporters`, `springs` or a
surface with `climb` is refused there and by the schema here, and so is a navmesh with a lift link. So the seeds of an arena use the one
part of its floor whose places all have a way to each other, and a pit under it that nobody leaves has a kill box, up to over its water.

## The arenas

A Turok pack holds the arenas that its cartridge made for its own matches, and no level of the story. Turok 1 has no matches, so the
`turok1` pack holds its fighters, weapons and pickups and no arena.

## How a fighter comes apart

MonkeyWars cuts a fighter into head, torso, arms and legs by its `gibs.json`, and keeps one without that file whole. `src/core/gibs.c`
makes the file from the model and the rig as they stand in the pack. For each part it tries planes along the bone, from the joint
outward, and keeps the one with the shortest closed ring and the least skin on the wrong side. A body that no plane fits is refused.

Each figure names what its cuts show: `CUTS_FLESH`, `CUTS_METAL` for a machine, which runs with oil, or `CUTS_NONE` for a body that
stays whole. None of the fighters so far is a machine, for those in armour are alive under it.

The check of a pack reads each sheet back against the skin once the overlays lie on it, by the rules of the game.

## The import audit

Every pack is audited as it is made, and one that no longer looks like its game is refused. `src/core/audit.h` states the measures, which are
the same for all games, and each `src/games/<game>/<game>.c` holds the `AuditRules` of its game: how far an arm may fold against the pose of
the cartridge, where an elbow points, and how a pickup turns and sounds. A new game brings its rules there and no code.

```sh
groundpack audit <pack> <your ROM or disc> <report.json>
```

writes the measures of each fighter beside those of its source, also for a pack that the audit refuses.

A fighter carries a weapon with the arms of its own idle clip where its game draws it armed. Only the fighters of Turok 1 and San Andreas have
authored arms, for no hand of theirs points a weapon ahead: the idle clip of San Andreas carries it across the body. `src/core/hold.h` explains the hold.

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

## The sounds of the fighters

Each catalog in `overlays/<pack>/audio/` names the ten cues of a character: `footstep`, `jump`, `land`, `swim`, `splash`, `pain`, `death`,
`gib`, `select` and `attack`. A cue that the source does not have stands in `missing`. These are the ones that no source has:

| Pack | Missing in the cartridge |
|---|---|
| all | `gib` |
| `turok1` | `select` but for Turok, whose shout for an extra life it is, `land` but for Turok, `jump` of the soldier, `attack` of Turok |
| `turok2` | `footstep`, for only steps in shallow water sound, `attack`, and `select` of Iggy, whose row in the table at 0x800D89D8 is -1 |
| `turok3` | `select`, `jump` of a fighter without a player voice, `attack` of those the story never fights, and `pain`, `jump` and `attack` of the Magmite, whose voices 16180 to 16190 hold no sample |
| `gtasa` | `jump` |

- The humans of Turok 1 speak by the event of a clip: event 53 plays 275 to 277 at a hit, and event 56 plays 267 to 269 at a death.
- The run of Turok names the step 188, whose sample is silent. He takes 181, the step of every other human there.
- **`quip`** and **`enemy_spot`** are optional. A bot says a quip now and then as it gets its target in sight. Any fighter says a line of
  `enemy_spot` as an enemy comes into view. The member `quip` says how often for both, with `chance` and `cooldown`.
- Carl Johnson alone has them: the 14 lines that the disc plays as he aims a gun at a person, context 175 of the speech table.

## Rules for a converter

- Take every byte range through `SOURCE_SPAN`, so the manifest shows where each file came from.
- Name the SHA-256 of each source that the converter was proved on. Any other source is refused.
- Every path is folder, pack id, then the file.
- Write no time, host, user or folder name. Two runs must give the same pack.
- Write each cartridge sample at 22050 Hz, the rate of its synthesizer, and give each song its measured gain.
- Refuse any surprise with `NEED`. Never guess and never fall back.

## License

[GPL-3.0-or-later](LICENSE). Shimmy, which the program holds, is under the MIT license.
