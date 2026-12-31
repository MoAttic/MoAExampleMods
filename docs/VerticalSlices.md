# Vertical slices

A slice is one fighter, one weapon and one map of a game, taken through every part of [Normalization](Normalization.md) and held against an
emulator. Once it passes, the next fighter, weapon or map of that game is a row of data. A part that needs new code for a second row shows
that the slice was not done.

## The slices

| Game | Fighter | Weapon | Map | What the pick proves |
| --- | --- | --- | --- | --- |
| Turok 1 | Longhunter, object 479 | Grenade Launcher | Level 48, the arena of Longhunter | A small level with 34 pieces of scenery. The game has no map for matches |
| Turok 2 | Turok, fighter 0 | Grenade Launcher, number 15 | Teleportastic, level 140 | Known splash scale, joint scales and light volumes. `parity/` has its case |
| Turok 3 | Joseph, actor 11 | Mag 60, number 9 | Pool Party, level 113 | Fog above and under water, and rounds that a shot spends and needs |
| TimeSplitters | Captain Ash, character 12 | Tommy Gun | Tomb | A sun, animated room lights and units of a metre |

Maps need `-DMODINSTALLER_MAPS=ON`. The default build stays without them. What each slice has to build first:

- **Turok 1:** spawns, a navmesh and authored dynamic light for level 48. `src/games/turok1/levels.c` exports the level as it is stored,
  with its fog and light rig. Its baked light and the handedness of its world are not proven.
- **Turok 2:** the splash scale in `src/core/later_weapon.c`.
- **Turok 3:** the health of the hero, the splash scale and whether level 113 stores vertex colors.
- **TimeSplitters:** a converter, for `src/games/` has none. `src/disc/` and `src/ps2/` read the disc.

## Reference

- **Nintendo 64:** an emulator with low level emulation of both the graphics chip and the sound chip, at the native size and without a
  filter, a texture pack or an overclock. High level graphics or sound is no reference.
- **PlayStation 2:** an emulator with software rendering at the native size, without patches or speed hacks.
- Name the program, its version, its settings and the SHA-256 of the image in each report.
- Pictures and sounds of a game stay untracked.

## Checklist

Take reference and port at the same place, direction, field of view and tick. A limit marked **set** stands in this repository today. The
others are proposals until the first slice has run.

| Part | Compare | Limit |
| --- | --- | --- |
| Starts | Place and yaw of every start | 0.001 m, set |
| Size | Height of the fighter and one door or wall beside it | 1 percent |
| Textures | Each texture, byte for byte | 0, set |
| Authentic light | Mean vertex color of each scenery object | 8 of 255, set |
| Authentic light | Five views of the map: mean of each channel, and the picture side by side | 5 of 255 |
| Fog | Color, and the distance at which a wall is fully fogged, above and under water | 8 of 255 and 2 percent |
| Dynamic light | The same five views: each lamp and sun has a source in the original, and no room is darker than half its old brightness | by eye and `light_keep.h` |
| Limbs | Bone lengths | 1 percent, set |
| Limbs | Pose of the fighter in idle, run, shoot, pain and death at three ticks each | 5 degrees a joint |
| Clips | Length of each clip | 1 tick |
| Damage | Points to the chest, the head and a limb, as a share of health | exact |
| Splash | Damage at the middle, at half the radius and past it | 2 percent of the radius |
| Ammunition | Rounds at the start, in a pickup, for a shot and at most | exact |
| Fire rate | Ten shots in a row | 1 tick a shot |
| Sounds | Fire, impact, pain, death and pickup: length, pitch and loudness against each other | 10 ms, 5 cents and 1 dB |
| Attenuation | One sound at 2, 10 and 30 m | 2 dB |

## Acceptance

Copy this block into the report of a slice. A slice passes when every line has its evidence.

```text
Slice: <game>, <fighter>, <weapon>, <map>
Image SHA-256:
Emulator, version, settings:
Pack commit and SHA-256:
[ ] Every fact of the slice in catalogs/normalization.json is read, or its reader says why it cannot be
[ ] No number of the slice stands in code that a row could hold
[ ] Authentic light: five views side by side with their numbers
[ ] Dynamic light: the same five views side by side
[ ] Size, limbs and clips: table of measures
[ ] Damage, splash, ammunition and fire rate: table of measures
[ ] Sounds and attenuation: table of measures
[ ] A second fighter, weapon or map of the game converts with data alone
[ ] Each line over its limit names the cause and its issue
```
