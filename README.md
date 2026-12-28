# MonkeyWarsModInstaller

Private. Makes additive MonkeyWars packs from a ROM or disc that the user owns.

1. **Extract** the game's own data on the user's machine.
2. **Convert** it to plain MoTech pack files.
3. **Apply** the overlays of this repository on top.

No game content is ever tracked here: no mesh, texture, sound, geometry, clip or slice of a ROM or disc.
Only code, schemas and authored overlays are.

```sh
monkeywars-modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]
monkeywars-modinstaller --bake-lighting [--user <the MonkeyWars user folder>]
```

The packs are `turok1`, `turok2`, `turok3` and `gtasa`. Without `--user` the program finds the user folder itself.
The program is one file, with the schemas and overlays inside it.

`--bake-lighting` bakes the light of every Rage Wars level from the pack that the game made of your cartridge, and lays `ragewars-light.pk3`
beside it in `games/ragewars/`. Run it again after the game has read the cartridge anew. An imported level gets its light while its
own pack is made. `--jobs <number>` limits the threads of a bake.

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
- `bake/`: the navmesh bake of the author. It alone needs C++, for Recast.
- `tools/`: the content gate, which the tests run.

## Build

```sh
CC=clang-23 cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

`-DMODINSTALLER_BAKE=ON` adds `navbake`. The tests build all their input in code.

## A new navmesh

A navmesh belongs to one `collision.bin`. After a change of the ground, make the pack, bake it and list the new digests:

```sh
navbake <pack file> <arena> <seeds.json> <navmesh.bin>
```

The bake refuses a start with no way to another one, water with no way out, and a fall that nobody comes back from.

## Rules for a converter

- Take every byte range through `SOURCE_SPAN`, so the manifest shows where each file came from.
- Name the SHA-256 of each source that the converter was proved on. Any other source is refused.
- Every path is folder, pack id, then the file.
- Write no time, host, user or folder name. Two runs must give the same pack.
- Write each cartridge sample at 22050 Hz, the rate of its synthesizer, and give each song its measured gain.
- Refuse any surprise with `NEED`. Never guess and never fall back.
