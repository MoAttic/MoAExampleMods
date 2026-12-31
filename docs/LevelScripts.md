# Level scripts

`scripts/levels/` is one [MoA](https://github.com/MoAttic/MoA) package for the moving and flashing parts of a level. **Nothing runs it yet.** MoA
has no compiler and no runtime, no pack holds a script, and MonkeyWars reads none. The platforms of every arena still stand where they
rest.

## Files

| Script | Drives | Asks the host for |
| --- | --- | --- |
| `siren.moa` | a warning light with its horn | `beacon::lamp` |
| `elevator.moa` | a lift that a touch or a signal calls | `mechanism::path` |
| `platform.moa` | a platform that never stops going back and forth | `mechanism::path` |
| `trigger.moa` | a switch or a zone that signals what it is linked to | `mechanism::zone` |

- `moa.json` is the manifest and `moa.capabilities.json` the host table, the whole contract between a script and MonkeyWars.
- `<name>.expect.json` is the case of each script. Its states and fuel are worked out by hand from the MoA pages, and no program ran them.
- The scripts hold no number of a level. No script and no host function names a game or a level.

## Host contract

- `engine::entity`, `engine::light`, `engine::sound` and `play::mechanism` are those of the MoA prototypes at `cb5b4a690c6d`. `engine::sound`
  gains `play_loop` and `stop` for the hum of a lift. `play::beacon` is new.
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

| Value | Turok 3 source | State |
| --- | --- | --- |
| Rise and slide of a platform | actor record of type 2, floats at `0x44` and `0x48` | read |
| Speed, waits, what calls it and its sounds | the same record of 120 bytes | not read |
| Way of a slide | the yaw of the instance or the record | not read |
| Siren object, its light, colour and rate | an actor of a Chapter 2 archive | not read |
| Link of a switch to a lift or a siren | instance row of 40 bytes or the actor record | not read |
