![MoTechExampleMods](docs/assets/motech-example-mods-banner.png)

An example repository for character, weapon, level, and scripting mods for [MoTech](https://github.com/MoAttic/MoTech) engine games, extracting packs locally from your own ROM and disc images.

> This repository contains code, schemas, and overlays only. No copyrighted game assets are included.

## Supported games

- [MonkeyWars](https://github.com/MoAttic/MonkeyWars)

## Install

A game that holds this library does it by itself: put your cartridge images (`z64`, `n64`, `v64`, or one in a `zip`) and your disc image (`chd`) into the `roms`
folder of the game and start it. Each pack that is missing or out of date is made then. Your images are only read.

## Use it in a game

This repository is a C library. A game links the target `moa_example_mods` and includes
[`moa_example_mods.h`](include/moa_example_mods.h), which holds the whole contract:

```cmake
FetchContent_Declare(MoAExampleMods GIT_REPOSITORY https://github.com/MoAttic/MoAExampleMods.git GIT_TAG <commit>)
FetchContent_MakeAvailable(MoAExampleMods)
target_link_libraries(game PRIVATE moa_example_mods)
```

```c
MoaModsFolders folders = {.roms = "<user>/roms", .user = "<user>"};
static MoaModsScan scan;
if (moa_mods_scan(&folders, progress, context, &scan) == MOA_MODS_OK && scan.count) {
    moa_mods_install(&folders, &scan, progress, context);
}
```

The library needs a C23 compiler, threads and nothing else. Each pack goes to `<user>/packs/<id>/<id>.rompack`. The reports have the fields of
the extraction screen of MoTech. [Building](docs/Building.md) tells how to run the same from a terminal.

## Supported game IDs

One image of each game is recognized, by its SHA-256. For a cartridge it is that of the `z64` image. Each line names the pack, the game and
the game ID.

- `turok1`, Turok: Dinosaur Hunter, `ntup`: `0b55834cd737391353c2359f225253e6a2e9bf2121080d376aef7f9a36871d44`
- `turok2`, Turok 2, `nt2x`: `9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b`
- `turok3`, Turok 3, `ntkp`: `26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706`
- `gtasa`, San Andreas for PlayStation 2, `slus-20946`: `3327c6ac90120448e3514f00f54234dfa0232a557b147a79be602d87076784b7`

## What a pack holds

Each pack holds playable characters with their sounds and clips. A Turok pack also holds what its cartridge stores, for your own mods:

- [every sound](docs/Building.md#every-sound) of the effect and instrument banks,
- [every picture and shape](docs/Building.md#every-picture-and-shape), as PNG and glTF files,
- [every figure](docs/Building.md#every-figure-and-move) with its joints and moves. Turok 2 and Turok 3 include the weapons the figures hold.

A default build makes no weapons, pickups or arenas for the game. [Building](docs/Building.md) names the switches that do.

## License

[GPL-3.0-or-later](LICENSE).
