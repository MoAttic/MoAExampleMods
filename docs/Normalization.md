# Normalization

Normalization turns what a converter extracts from a game into the sizes, light, sounds, damage and bodies of a MonkeyWars pack. It belongs
to this repository. `catalogs/normalization.json` holds the facts of each game under the schema `modinstaller.normalization/1`,
`src/core/normalization.h` reads them, and tests hold the constants of the converters to them. [VerticalSlices](VerticalSlices.md) proves
them against an emulator, one slice for each game.

## Layers

- **Decomp:** states raw facts that its image proves, in its own catalog. It knows no metre and no gain.
- **Converter:** `src/games/<game>/` alone knows the offsets of its game. What all games share stands in `src/core/`.
- **MoTech:** takes metres with y up and right handed axes. It knows no source game.

A fact that nobody read is null or `unproven`. A reader that asks for a null number is refused.

## Size

| Game | Hero height | Player radius | `metres_per_unit` | Unit in a pack |
| --- | --- | --- | --- | --- |
| Turok 1 | 89 | 20.48 | 0.02 | 0.04 m |
| Turok 2 | 184.32 | 40.96 | 0.01 | 0.02 m |
| Turok 3 | 184.32 | 40.96 | 0.01 | 0.02 m |
| Rage Wars | 184.32 | 40.96 | 0.01 | 0.02 m |
| TimeSplitters | 1.8 | 0.5 | 1 | 2 m |

- A unit is right when the hero stands from 1.7 to 1.9 m tall. The check refuses another one.
- The table states the unit of a Turok 3 match. Its story shows the hero smaller against the world: actor 0 is 114.688 units tall, and its
  drawn body measures 114.57, where a fighter of a match stands 184.32. A stored archive that is no arena of the matches takes
  `0.02 * 184.32 / 114.688` m a unit in a pack, so a fighter fits it. A door of 136.2 units in archive 14 would else be lower than he is.
- The first four games share an engine, and their player has a radius of 0.4096 m. TimeSplitters does not, so that radius is no rule for it.
- `world_gain` is 2, since MonkeyWars draws a level at twice its true size. A figure and what it holds take no gain.
- A model measures `model units * draw_scale * metres_per_unit`. A pickup has 0.35 in all three Turok games, a view model 0.1 in the later
  two, a figure 1.5 in Turok 3 and 1.05 in TimeSplitters.

## Authentic light

Authentic light shows what the original screen shows. It is normalized in units and axes and never in its look.

- Colors stay as stored and are combined as stored, without a linear step, a tone curve or an exposure. A sum stops at white.
- Fog keeps the depth curve of the console. `near_plane`, the start on the screen depth and the far plane give its two distances. In all
  three Turok games it starts at 995 of 1000 at the latest, and the sky has its color.
- `sampling` is three-point on the cartridges. A smoother filter changes the look.
- The first four keys of `lighting` say where each part stands: `normals`, `light_rig`, `fog` and `baked`. The export of every level writes
  `baked` as absent for Turok 1, as `light_volumes` for Turok 2, and as `vertex_colors` for a level of Turok 3 whose placed objects hold
  colors, else absent. The export does not paint those colors of Turok 3 yet, and its report says so.

**Dynamic light** is authored in an overlay or a light profile on top of the same geometry. It starts from `light_rig`, `baked` and
`dynamic_hints`, so lamps and suns stand where the original shows light, and it never changes the authentic files.

## Sound

- **Rate:** the synthesizer of all three Turok games runs at 22050. The rate in a bank is not the one that plays. Pitch stays in cents.
- **Loudness:** a song gets the gain that brings it to `music_dbfs`. `src/core/loudness.c` brings every other sound to the target of its
  kind in `loudness_dbfs`, and no sound passes `peak`. The kinds are the voice and the body of a character, a weapon, a pickup and a level.
  The targets are the same for all games, so the balance between the effects of one game is not kept.
- **Volume:** an effect stores a step from 0 to 90 and no volume. The program turns it into `full_volume * ((90 - step) / 90)^5`, and the
  synthesizer squares that. The layers of one effect are mixed at this gain. All sounds of the effect banks of Turok 2 and Turok 3 are at
  127, so nothing else changes the balance of layers. The layers of Turok 1 are mixed alike, since nobody read where it keeps the step.
- **Attenuation:** `falloff` is `record` when each effect says how it fades. The upper two bits of its flags give `steep`, `square`,
  `plain` or silence, and the cue table takes that word. `hearing_range` ends `steep` and is 61.44 m of a level in all three games, where
  MonkeyWars ends it too. The squares of the ranges of `square` and `plain` are 1.25 and 1.5 times as large. In the other games all
  effects take one word, which a person chose.
- **Range:** `range_limit` says what the far plane of the camera does. Turok 2 and Rage Wars take the larger of the two, `at-least`, and
  Turok 3 the smaller, `at-most`. MonkeyWars takes the range alone. Turok 1 reads its range from `0x8011988C`, outside of its
  stored program, and nobody found what writes it, so its `hearing_range` is null.
- **By hand:** a `suppressed` shot is `steep` whatever its record says.

| Game | Table of the steps | Range | Fade | Flags of an effect |
| --- | --- | --- | --- | --- |
| Turok 1 | `0x8008D314` | not read | `1 - x`, `1 - x^2` or `1 - x^3` at `0x8008B190` | not read |
| Turok 2 | `0x80276504` | `0x800AAE78` | `0x8027514C` | `0x80279348` |
| Turok 3 | `0x80248D54` | `0x800F972C` | `0x80247854` | `0x8024BE38` |

Those of Rage Wars stand in `channel.c` and `soundinfo.c` of its decomp. The start delay, the chance and the volume ramp of a layer are
known in Turok 2 and Turok 3 and are not in a pack.

## Damage and ammunition

- **Damage:** a hurt takes the same share of 100 points as it takes of the health of the hero. The hero has 100 in Turok 2 and 1.0 in
  TimeSplitters. The later fighters of Turok 2 start with 60 to 140, which a pack does not hold.
- **Splash radius:** Turok 2 multiplies the stored halfword by 0.04, at `0x80239e28` with the constant at `0x800a92e4`, and adds the
  collision radius of the target. Its grenade reaches ten player radii, 4.096 m. `src/core/later_weapon.c` takes the high byte as world
  units instead, 10.24 times too small. A mode with a `splash_radius` of its own does not depend on that.
- **Kind:** each weapon draws on one store: `bullets`, `energy`, `explosives`, a pool of `src/core/ammo_pool.c` or `none`. The kind number
  of a game never goes into a pack.
- **Rounds:** `ammo_record` names what the record of a weapon states. `monkeywars.weapon/1` has `cost` and no field for the rounds that a shot
  needs at least. The Mag 60 of Turok 3 spends 3 and needs 1 in the story, so a pack cannot say that.

## Bodies

- **Limbs:** each converter names the joints of its skeleton: `pelvis`, `chest`, `head`, and on both sides `upper_arm`, `forearm`, `hand`,
  `thigh`, `shin` and `foot`. A joint without a counterpart keeps a name of its own.
- **Pivots:** a joint stands where the skeleton of the game has it. A bone keeps one length in all clips, within 1 percent of the source.
- **Hit zones:** Turok 2 scales damage by joint, from 0.25 to 10. Turok 3 gives a joint a hit class. A weapon of a pack has `head` and `limb`
  factors alone.
- **Gib zones:** head, torso, two arms and two legs. `src/core/gibs.c` cuts them from the skin, and no game states them.
- **Motion:** a clip has its own rate in Turok 2 and 3. Effects count 15 ticks a second, and a pickup turns by 75 degrees a second.

## Columns of a catalog

| Kind | Section | Columns that the three Turok catalogs share |
| --- | --- | --- |
| Models | `characters` | id, name, actor, object, object_id, variant, joint_parents, clips |
| Weapons | `weapons` | id, name, number, family, first_person, held, pickup, dropped, menu_model |
| Bosses | `bosses` | id, name, level, level_name, forms, minions, arena, music, phases |
| Levels | `arenas` | id, name, level, level_name, group, modes, arena, music, player_starts, nav_points, nav_links, weapon_spawns, other_spawns |
| Pickups | `pickup` of a weapon | object, object_id |
