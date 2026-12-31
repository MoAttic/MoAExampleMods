# Building

## The programs

The build needs CMake 3.25, a C23 compiler such as GCC 14 or Clang 23, and git. CMake fetches the
library of the window at the commit that `CMakeLists.txt` pins.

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
It builds in `build-ci`, or in the folder that `CI_BUILD_DIR` names, and a second run compiles only what changed. The environment variable
`FETCHCONTENT_BASE_DIR` names one folder for the pinned sources of all builds. Without it each build folder fetches its own copy.

A default build makes packs with playable characters alone, with their sounds and clips. A Turok pack also holds the sounds, pictures,
shapes and figures that the sections below name. `-DMODINSTALLER_ITEMS=ON` also makes the weapons and the pickup
looks, and what [Items](Items.md) says of those holds for such a build alone.
The `gtasa` pack holds Carl Johnson, Big Smoke and the bike on which Carl Johnson leaves character select. `select_exit.json` of a fighter
(`motech.select-exit/1`) names that move, the prop and the way. `-DMODINSTALLER_MAPS=ON` also makes the maps.
What [Arenas](Arenas.md) says holds for such a build alone. `-DMODINSTALLER_VERSION=<version>` sets what `--version` prints.

`.github/workflows/release.yml` runs on GitHub alone, for a `v1.0.<patch>` tag or by hand. It builds Linux x86_64 and Windows x64 with
characters alone and publishes both archives with `SHA256SUMS`. Each archive holds the program and the licenses. A push to `main` publishes
nothing.

`-DMODINSTALLER_BAKE=ON` adds `navbake`. The tests build all their input in code.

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
