# Baking and proof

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
