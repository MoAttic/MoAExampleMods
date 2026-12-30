# Fighters

## How a fighter comes apart

MonkeyWars cuts a fighter into head, torso, arms and legs by its `gibs.json`, and keeps one without that file whole. `src/core/gibs.c`
makes the file from the model and the rig as they stand in the pack. For each part it tries planes along the bone, from the joint
outward, and keeps the one with the shortest closed ring and the least skin on the wrong side. A body that no plane fits is refused.

Each figure names what its cuts show: `CUTS_FLESH`, `CUTS_METAL` for a machine, which runs with oil, or `CUTS_NONE` for a body that
stays whole. None of the fighters so far is a machine, for those in armour are alive under it.

The check of a pack reads each sheet back against the skin once the overlays lie on it, by the rules of the game.

## The import audit

Every pack is audited as it is made, and one that no longer looks like its game is refused. `src/core/audit.h` states the measures, which are
the same for all games, and each `src/games/<game>/<game>.c` holds the `AuditRules` of its game: how far an arm may fold against the pose of
the cartridge, where an elbow points, and how a pickup turns and sounds. A new game brings its rules there and no code.

```sh
groundpack audit <pack> <your ROM or disc> <report.json>
```

writes the measures of each fighter beside those of its source, also for a pack that the audit refuses.

A fighter carries a weapon with the arms of its own idle clip where its game draws it armed. Only the fighters of Turok 1 and San Andreas have
authored arms, for no hand of theirs points a weapon ahead: the idle clip of San Andreas carries it across the body. `src/core/hold.h` explains the hold.

## The sounds of the fighters

Each catalog in `overlays/<pack>/audio/` names the ten cues of a character: `footstep`, `jump`, `land`, `swim`, `splash`, `pain`, `death`,
`gib`, `select` and `attack`. A cue that the source does not have stands in `missing`. These are the ones that no source has:

| Pack | Missing in the cartridge |
|---|---|
| all | `gib` |
| `turok1` | `select` but for Turok, whose shout for an extra life it is, `land` but for Turok, `jump` of the soldier, `attack` of Turok |
| `turok2` | `footstep`, for only steps in shallow water sound, `attack`, and `select` of Iggy, whose row in the table at 0x800D89D8 is -1 |
| `turok3` | `select`, `jump` of a fighter without a player voice, `attack` of those the story never fights, and `pain`, `jump` and `attack` of the Magmite, whose voices 16180 to 16190 hold no sample |
| `gtasa` | `jump` |

- The humans of Turok 1 speak by the event of a clip: event 53 plays 275 to 277 at a hit, and event 56 plays 267 to 269 at a death.
- The run of Turok names the step 188, whose sample is silent. He takes 181, the step of every other human there.
- **`quip`** and **`enemy_spot`** are optional. A bot says a quip now and then as it gets its target in sight. Any fighter says a line of
  `enemy_spot` as an enemy comes into view. The member `quip` says how often for both, with `chance` and `cooldown`.
- Carl Johnson alone has them: the 14 lines that the disc plays as he aims a gun at a person, context 175 of the speech table.
