# Normalization

Normalization turns what a converter extracts from a ROM into the sizes, axes and light of a MonkeyWars pack. It belongs to this
repository. `catalogs/normalization.json` holds the numbers under the schema `modinstaller.normalization/1`, `src/core/normalization.h`
reads them, and a test holds the constants of the converters to them.

## Layers

- **Decomp:** states raw facts that its ROM proves, in its own catalog. It knows no metre and no gain.
- **Converter:** `src/games/<game>/` alone knows the offsets of its game. What all games share stands in `src/core/`.
- **MoTech:** takes metres with y up and right handed axes. It knows no source game.

A fact that nobody read is null or `unproven`. A reader that asks for a null number is refused.

## World scale

A player has a collision radius of 0.4096 m in every source game, so a source unit is 0.4096 m over that radius. MonkeyWars draws a level
at twice its true size.

| Game | Player radius | True unit | `world_gain` | Unit in a pack | Constant |
| --- | --- | --- | --- | --- | --- |
| Turok 1 | 20.48 | 0.02 m | 2 | 0.04 m | `TUROK1_METRES` |
| Turok 2 | 40.96 | 0.01 m | 2 | 0.02 m | `TUROK2_METRES` |
| Turok 3 | 40.96 | 0.01 m | 2 | 0.02 m | `TUROK3_METRES` |
| Rage Wars | 40.96 | 0.01 m | 2 | 0.02 m | `METRES` of `join.c`, which no test reads |

The radius of Turok 3 was read from its dump. The others come from the notes in `turok1.h` and `turok2.h`. The `size` of an arena row of
Turok 2 is one more gain, for that arena alone.

## Item scale

A model in a level measures `model units * draw_scale * true unit * world_gain`. A figure and what it holds take no `world_gain`.

- `draw_scale` is the number that the game draws the model with. For a pickup it is 0.35 in all three Turok games, `PICKUP_SCALE`.
- The sizes of figures, view models and held weapons are authored here. Their `draw_scale` is not read, so it is null.
- **Splash radius:** `splash_radius_scale` is the world units for each stored unit. The damage routine of Turok 2 at `0x80239e28`
  multiplies the stored halfword by 0.04, the constant at `0x800a92e4`, and adds the collision radius of the target. Its grenade reaches
  409.6 world units, ten player radii, which is 4.096 m. In the other games the scale is not read and is null.
- `src/core/later_weapon.c` does not use that scale. It takes the high byte of the halfword as world units, so for Turok 2 it gives a
  radius 10.24 times too small. A mode with a `splash_radius` of its own does not depend on that.

## Light

| Key | Turok 1 | Turok 2 | Turok 3 | Rage Wars |
| --- | --- | --- | --- | --- |
| `normals` | vertex | vertex | vertex | unproven |
| `light_rig` | unproven | level | game | unproven |
| `fog` | unproven | region | region | unproven |
| `baked` | unproven | light volumes | vertex colors | vertex colors |
| `dynamic_hints` | effects | effects | effects | unproven |

- **Authentic light** is what the cartridge holds: the first four keys. It goes into `authentic` of `motech.lights/1` and into
  `motech.atmosphere/1`.
- **Dynamic light** is authored in an overlay or a light profile, and goes into `dynamic`. No converter reads the lights of effects.

## Rows

The catalogs of the three Turok decomps share these columns. A decomp may state more.

| Kind | Section | Columns |
| --- | --- | --- |
| Models | `characters` | id, name, actor, object, object_id, variant, joint_parents, clips |
| Weapons | `weapons` | id, name, number, family, first_person, held, pickup, dropped, menu_model |
| Bosses | `bosses` | id, name, level, level_name, forms, minions, arena, music, phases |
| Levels | `arenas` | id, name, level, level_name, group, modes, arena, music, player_starts, nav_points, nav_links, weapon_spawns, other_spawns |
| Pickups | `pickup` of a weapon | object, object_id |

## Gaps

- `motech.weapon/1` has `cost` and no field for the rounds that a shot needs at least. The Mag 60 of Turok 3 spends 3 and needs 1 in the
  story, so a pack cannot say that.
- TimeSplitters has no converter here and no row in the file.
