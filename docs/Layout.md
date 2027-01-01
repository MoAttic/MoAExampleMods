# Layout

## Folders

- `include/`: the one header of the library.
- `src/install/`: the scan of the ROM folders, the install of a pack, the memory of the files and the counts of the assets. `main.c` is
  the same from a terminal.
- `src/core/`: readers, writers, the pack with its manifest, and overlay apply. It names no game. `levels/` writes every level archive, `shapes/` every
  picture and shape as the cartridge stores it, and
  `figures/` every object with joints and moves, with its moves and the weapons it holds.
- `src/disc/`, `src/ps2/`: disc images in every form with their codecs, and the forms of the console.
- `src/games/<game>/`: one converter each, which uses no other game.
- `catalogs/`: the facts of a decomp catalog that a converter reads. It holds no coordinate. `turok2.json` (`modinstaller.turok2-catalog/1`)
  is an extract of the catalog of a Turok 2 decomp, and no other schema is read. `asset-counts.json` holds the least counts of the
  [gate](Building.md) over the assets.
- `overlays/<pack>/`: `overlay.json` lists each overlay with its digest and the digest of its base. A seeded overlay names
  source placements by number, so no extracted coordinate is tracked.
- `schemas/`: one schema for each JSON file, named by the text of its field `schema`: `motech.rig/1` stands in
  `motech.rig.1.schema.json`. `motech.*` and `monkeywars.*` are what the game reads and `modinstaller.*` stays in here. A JSON file of a pack is
  named after its schema, but for `pickups.json` with its `monkeywars.pickup/1`. One that no schema covers is refused.
- `bake/`: the light bake and the navmesh bake of the author. The navmesh bake alone needs C++, for Recast.
- `scripts/levels/`: the MoA package for lifts, platforms, switches and sirens. No pack holds it yet, see [LevelScripts](LevelScripts.md).
- `scripts/weapons/`: the MoA package for the hands of every weapon. No pack holds it yet, see [Items](Items.md#the-script).
- `tools/`: the gate of the content, which the tests run, and the gate of the external names, which the build runs.
- `parity/`: the cases of `cakeunbake parity`, one file each, `packfacts`, the program that says what a pack holds, and `editions`, which
  compares the packs of all releases of a game.

## Rules for a converter

- Take every byte range through `SOURCE_SPAN`, so the manifest shows where each file came from.
- Name each image that the converter was proved on in its table of [editions](Editions.md). Any other one is refused.
- Read a fixed place through `source_place`, and a member by its number through `source_member`.
- Every path is folder, pack id, then the file.
- Write no time, host, user or folder name. Two runs must give the same pack.
- Write each cartridge sample at 22050 Hz, the rate of its synthesizer, and give each song its measured gain.
- Refuse any surprise with `NEED`. Never guess and never fall back.
