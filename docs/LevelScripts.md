# Level scripts

`scripts/levels/` is one [MoA](https://github.com/MoAttic/MoA) package for the moving and flashing parts of a level. The tests of MonkeyWars run it in the
MoA plugin of MoTech. **No match runs it yet:** no pack holds a script and a level cannot name one, so the platforms of every arena still
stand where they rest.

## Files

| Script | Drives | Asks the host for |
| --- | --- | --- |
| `siren.moa` | a warning light with its horn | `beacon::lamp` |
| `elevator.moa` | a lift that a touch or a signal calls | `mechanism::path` |
| `platform.moa` | a platform that never stops going back and forth | `mechanism::path` |
| `trigger.moa` | a switch or a zone that signals what it is linked to | `mechanism::zone` |

- `moa.json` is the manifest and `moa.capabilities.json` the host table, the whole contract between a script and MonkeyWars. It is the same file as in
  `scripts/weapons/`: the engine modules of MoTech `ad543d466298` and then `code/assets/moa/` of MonkeyWars.
- `<name>.expect.json` is the case of each script. Its states and fuel are worked out by hand from the MoA pages, and no program compared them.
- The scripts hold no number of a level. No script and no host function names a game or a level.

## Host contract

- MoTech defines the `engine::` modules and MonkeyWars the `play::` modules. The host refuses a table with another engine part.
- Lengths are metres of the level, thus source units times `metres_per_unit` times `world_gain` of
  [Normalization](Normalization.md). Times are seconds and angles radians.
- `start` comes once, before every other event of an object. `tick` comes at the fixed rate.
- `travel` counts from the place where the object stands in the level, so 0, 0, 0 is home. The host moves the drawn mesh and its
  collision together and carries who stands on it.
- `at_goal` is false from the travel until the object arrives.
- `set_group` moves live lights alone. Light that is painted into a level does not change.
- `signal` reaches the objects that the level links to the sender, in the order of their ids.
- The cues are `siren`, `lift_start`, `lift_move`, `lift_stop` and `trigger`. A pack names the sound of each, and the host refuses a level
  whose script plays a cue that it lacks.
- State of a script belongs in the state hash and the saves of the host, or two machines part.

## Trials

A custom Trial is a script as well. It takes the same package form, host table, `start` and `tick`, with a module of its own for rooms and
links. A script of a Trial and one of a level never call each other. The host hands on what one of them did as an event.

## What a level has to state

`level.json` needs a list of such objects: the instance, the script and entity, its values and its links. MonkeyWars refuses an unknown member,
so its reader and the schema change together, once something runs a script.

Until then an archive of Turok 3 with a platform that rises or slides gets `mechanisms.json` beside its `level.json`, under the schema
`modinstaller.mechanisms/1`. Each entry names the instance, its object and actor, the flags of the platform and a `path` with the members of
the struct `play::mechanism::Path`. It names no script, since what starts a platform is not read.

| Value | Turok 3 source in the record of type 2 (120 bytes) | State |
| --- | --- | --- |
| Rise and slide | floats at `0x44` and `0x48`, source units | exported |
| Time of one way, wait before it leaves, wait before it returns | floats at `0x50`, `0x64` and `0x68`, ticks of 1/15 s | exported |
| Heading of a slide | float at `0x4C`, radians | exported as stored; how it adds to the yaw of the instance is not proven. No platform of Chapter 2 slides |
| What starts it | flags at `0x3C` | exported as `platform_flags`; the meaning of the bits is not read |
| Its sounds | none of the fields of the record names a sound | not found |
| Siren object, its light, colour and rate | no record of a Chapter 2 archive was identified as one | not found |
| Link of a switch to a lift or a door | part 7 of an archive holds two tables of 24-byte event rows under ids, but no id was found in an instance row or an actor record | not read |

The field names of the record follow the actor layouts of the Turok3Decomp repository. Turok 3 holds each of them 4 bytes further on than that
repository lists it.
