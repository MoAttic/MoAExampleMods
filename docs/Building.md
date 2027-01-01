# Building

## The library and its programs

The build needs CMake 3.25, a C23 compiler such as GCC 14 or Clang 23, and git for the content gate. On Debian 13:

```sh
sudo apt-get install git cmake make gcc libc6-dev
cmake -S . -B build
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

`modinstaller` does from a terminal what a game does at its start:

```sh
build/modinstaller --roms <folder with your images> --user <the user folder of the game>
```

It makes each pack that is missing or out of date, and a second run makes none. A pack names in `converter.build` of its manifest the digest of
the converters, the assets and the switches that made it. Another digest makes it out of date.

Any release that [Editions](Editions.md) lists will do, in any form of its file. `build/modinstaller --look <image>` tells what a file is.

With `--report <file>` the same command is the gate of an author. Put the reference image of each of the three Turok games into the folder:

```sh
build/modinstaller --roms <folder with the cartridges> --user <a folder> --report counts.json
```

The report (`modinstaller.asset-counts/1`) says for each Turok pack how many levels, moves, pictures, shapes and sounds were read, are
empty in the image, and hold bytes that the pack does not take. Only a build with maps counts levels. A pack with any count below
`catalogs/asset-counts.json` is not installed, and the command ends with status 1. A missing cartridge ends it as well, without a report.
A change that moves the counts on purpose replaces that file with the report of a build with `-DMODINSTALLER_MAPS=ON`.
The gate knows a pack by its id alone and never by its image. The counts are those of the reference images, and another release may hold a few
pictures less.

The library is built for Windows on Linux with MinGW-w64, from the Debian package `gcc-mingw-w64-x86-64-posix`:

```sh
cmake -S . -B build-windows -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc-posix -DCMAKE_EXE_LINKER_FLAGS=-static
cmake --build build-windows --parallel
```

Every external name of the library starts with `moa_mods_`, so it stands beside any game. `src/core/symbols.h` gives the names that prefix, and
the build runs `name_gate`, which prints the lines that it lacks. The test `host` builds a small game with the library in it.

`CC=gcc ci/build` runs what CI runs: a default build and one with items and maps, each with the unit tests and the content gate.
It builds in `build-ci`, or in the folder that `CI_BUILD_DIR` names, and a second run compiles only what changed.

A default build makes packs with playable characters alone, with their sounds and clips. A Turok pack also holds the sounds, pictures,
shapes and figures that the sections below name. `-DMODINSTALLER_ITEMS=ON` also makes the weapons and the pickup
looks, and what [Items](Items.md) says of those holds for such a build alone.
The `gtasa` pack holds Carl Johnson, Big Smoke and the bike on which Carl Johnson leaves character select. `select_exit.json` of a fighter
(`motech.select-exit/1`) names that move, the prop and the way. `-DMODINSTALLER_MAPS=ON` also makes the maps.
What [Arenas](Arenas.md) says holds for such a build alone.

`-DMODINSTALLER_BAKE=ON` adds `navbake` and fetches Recast. The environment variable `FETCHCONTENT_BASE_DIR` names one folder for it that all
builds share. The tests build all their input in code.

## Every sound

Every Turok pack holds every sound of both banks of its cartridge, as the cartridge stores it: decoded, not mixed and not made louder.
`audio/<id>/sfx/<number>.wav` is the effect with that number, and `audio/<id>/instruments/<instrument>-<number>.wav` a sound of an
instrument of the music. `data/<id>/sounds.json` names every number with its file and its loop, or as empty.

## Every picture and shape

Every Turok pack also holds every picture and every shape of its cartridge under the numbers of the cartridge.
`textures/<id>/pictures/<picture>_<frame>.png` is one frame or palette of a picture, a grey one as grey with alpha.
`models/<id>/shapes/<object>_<variant>.glb` is one variant of an object with the stored coordinates, in the units of the cartridge,
with no scale and no pose. Each vertex names its joint in `_JOINT`. `data/<id>/pictures.json` and `data/<id>/shapes.json` name every
number with its files, or as empty. The game lists none of these files in `pack.json`.

## Every figure and move

Every Turok pack holds every object of its cartridge that has joints and moves. `data/<id>/figures.json` lists each with the parent of
every joint, its moves and its variants, which point at the shapes. `data/<id>/figures/<object>.bin` holds the moves as little endian
floats. From `offset` come the rest places of the move, one for each of its `joints`, then each of its `frames` with as many places. A
place is the offset from the parent and a rotation x, y, z, w. A move may hold fewer places than the figure has joints. A Turok 1 move
also has the turn of its root, one number for each frame from `turn_offset`, as stored. Which way it turns is open, so nothing applies it.

Turok 2 object 83 holds the ten players and then ten weapons, and Turok 3 object 7 holds 17 bodies and then 14 weapons. Each weapon is
the shape of its variant and hangs on the `joint` of the right hand.

## Every level archive

A build with `-DMODINSTALLER_MAPS=ON` also holds every level archive of a Turok cartridge as it is stored, as the arenas `a000`
and on. `data/<id>/levels.json` names each archive as an arena or with the reason of its refusal, and the scale of its units. A
default build holds none of them.

These arenas have no spawns and no navmesh, which the game needs to run a match on them. Their `level.json` holds the light of the
cartridge in `lighting`. MonkeyWars refuses that member until its arena reader takes it.

An imported level gets its light while its own pack is made. `--jobs <number>` limits the threads of that bake, and only a build with maps
takes it.
