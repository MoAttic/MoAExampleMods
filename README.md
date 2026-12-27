# MonkeyWarsModInstaller

Private. Makes additive MonkeyWars packs from a ROM or disc that the user owns.

1. **Extract** the game's own data on the user's machine.
2. **Convert** it to plain MoTech pack files.
3. **Apply** the overlays of this repository on top.

No game content is ever tracked here. That covers meshes, textures, audio, geometry, clips and any slice of a ROM or disc.
Only code, schemas and authored overlays are.

```sh
python3 -m install --pack <id> --source <your ROM or disc> --user <the MonkeyWars user folder>
```

## Layout

- `core/`: readers, writers, the pack with its manifest, and overlay apply. It names no game.
- `games/<game>/`: one converter package each. It offers `PACKS` and imports no other game.
- `overlays/<pack>/`: `overlay.json` lists each overlay with its digest and the digest of its base. The kind `place` lays the
  file down. The kinds `seeded`, `cues` and `clip-patch` need a handler of the converter, which joins them with converted
  files. A seeded overlay names source placements by number, so no extracted coordinate is tracked.
- `schemas/`: one schema for each JSON file. A file that no schema covers is refused.
- `install/`: the command above.
- `tools/clean_gate.py`: refuses game content. CI runs it.
- `tools/name_scan.py`: finds names of other games in a public checkout and its commits.

## Clips

The clip `portrait` loops, and character select plays it. A character may carry `preview` in `pack.json`: `yaw`, `zoom`,
`right` and `up` of its view there. The third source gives its two fighters a breath in `portrait` and a `preview`.

A figure may lack any of the 13 clips of `schemas/defs.json`. Its entry in `pack.json` lists the moves that it has, and the
game holds the first one for each that it lacks. The `clip-patch` overlay of a figure sets a two hand weapon hold on every clip but `death` and adds the clips the source does not have.

The hold is one for all figures, in lengths of an arm. It keeps the weapon level on the line of fire in every frame, whatever
the torso does, for the game puts the grip of each gun at `tag_weapon` and leans the chest to aim. Every tag has the axes of
the model in the first frame of `idle_breath`. The four clips that step over the ground start where the left foot is
highest, because the game plays them in one stride.

Its `timing` list fits the pace of a converted clip to the game. The export itself stays as the source has it.

- `trim`: the first and the last source frame to keep.
- `speed`: source frames for each frame of the clip. 0.5 lasts twice as long, and a smooth curve fills the frames between.
- `close`: frames that ease from the last pose back to the first. With 0 a loop runs straight on from its last pose.

The game's own player clips hold 15 frames a second. A run lasts 0.60 s, a side step 0.53 s and a death 1.40 s.

## The contract

`core/catalog.py` holds the types that every part of an as is export shares. `games/<game>/layout.py` holds the one data row
of a cartridge. `pack.json` has the schema `motech.pack/2` and lists each fighter and arena in menu order. It shows
everything at once. A pack may bring `unlocks`, steps that open its own fighters, arenas and weapons one after another.

## Music

An arena may bring music in `pack.json`: one track, or a list from which the game picks one at each match start. The three
cartridges give a level its music as a song number in each region, and an arena gets the songs of the levels it stands for.
`core/n64music.py` writes a song as a MIDI file and the instruments of the pack as `data/<pack>/music.bin` with their samples.
The game mixes the song itself, so no recording is made here. `games/<game>/music.py` holds the offsets and the levels.

## Light

A level with a `bake` in its light overlay gets its light baked while the pack is built, with rays in plain Python. The
bake reads `light_scene.bin` and `light_scene.json`: triangles, instances, materials and lamps in the layout that a ray
tracing renderer needs. It writes `<level>_lightmap.png` and `lightmap.bin`, the place of each corner in it. A person sets
the lamps. The exposure comes from the light of the cartridge, so a dark level stays dark.

The game lights a pack arena by `lights.json` and does not read this bake yet. The live rig of a level must therefore
light it on its own, with or without a bake.

## Rules for a converter

- Take every byte range through `Source.span`, so the manifest shows where each file came from.
- Name the SHA-256 of each source that the converter was proved on. Any other source is refused.
- Every path is folder, pack id, then the file. The game masks a pack that holds a file of another one.
- Write no time, host, user or folder name. Two runs must give the same pack.
- Raise `SourceError` on any surprise. Never guess and never fall back.

## Checks

```sh
bin/test
bin/lint
```

The tests build all their input in code. Python 3.12 or newer is enough to install a pack.
