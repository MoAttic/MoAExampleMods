# Fighters

## How a fighter comes apart

MonkeyWars cuts a fighter into head, torso, arms and legs by its `gibs.json`, and keeps one without that file whole. `src/core/gibs.c`
makes the file from the model and the rig as they stand in the pack. For each part it tries planes along the bone, from the joint
outward, and keeps the one with the shortest closed ring and the least skin on the wrong side. All looks of a fighter share one sheet, so a
plane has to fit each of them. A body that no plane fits is refused.

Each figure names what its cuts show: `CUTS_FLESH`, `CUTS_METAL` for a machine, which runs with oil, or `CUTS_NONE` for a body that
stays whole. None of the fighters so far is a machine, for those in armour are alive under it.

The check of a pack reads each sheet back against the skin once the overlays lie on it, by the rules of the game.

## The clips

The game plays 16 named clips, and it refuses a fighter that lacks one. A clip comes from the source when the source has one, and an
overlay in `overlays/<pack>/anims/` makes the others over it. These are made, since no clip of the source shows them:

| Fighters | Made over another clip |
|---|---|
| Turok of `turok1` | `run_back`, `strafe_left`, `strafe_right`, `climb`, `swim_idle`, `shoot` |
| the others of `turok1` | the same and `swim_forward` |
| `turok2` | `shoot` |
| the humans of `turok3` | `run_back`, `shoot` |
| the Raptor of `turok3` | `strafe_left`, `strafe_right`, `climb`, `shoot` |
| `gtasa` | `jump`, `climb`, `shoot` |

- The sources of `turok2` and `gtasa` hold shots. They move the arms alone, and the weapon hold sets the arms, so the kick is made instead.
- In a match each fighter breathes in the idle clip that his game shows him armed in. In the bay of character select Big Smoke stands in
  `Idlestance_fat` and Carl Johnson in `IDLE_stance`.
- A source also holds clips that the game has no name for, such as a crouch, a swim back and further falls. The pack leaves them out.

[The clips of an attack](Attacks.md) says how `swing`, `stab` and `throw` are made.

## The portraits

A portrait is a picture of 180 by 180 pixels with a clear background. `src/core/skin.c` draws it from the model as the pack is made, so it
needs no picture of ours. The `Framing` of a fighter names a clip of the source and its frame for the pose, then the size and the view. Each
fighter has his own, as those of Rage Wars do.

## Which body and which clips a fighter gets

A game may show a fighter in more than one body: that of its matches, that of its story and that of its cutscenes. Every pack follows
one rule, and `src/core/pairing.c` applies it to the bodies as they stand in the cartridge:

1. The fighter wears the whole body with the most triangles. A whole body has a head, a trunk, both arms and both legs, so a bust of a
   close shot never wins.
2. It plays the set of clips that shows the most of its moves. A clip counts by its motion number, which the objects of a game share.
3. Where the two come from different objects, the body is laid on the joints of that set and plays its clips. That is the retrofit.
4. Of two that are equal, the one of the matches is taken.

The bodies that were not chosen stay as further looks. A body whose own clips show more moves than a match does is refused with its
name, for then its own clips have to be read and no retrofit is right.

`preview_model` in an entry of `pack.json` names a second model on the same rig that the menus alone show, and `preview_clips` names
clips for it in `data/<pack>/<fighter>/preview_clips.json`. An export needs them only where the best body cannot be worn in a match. No fighter here is such a case, so each entry
holds one model.

## Further looks

`data/<pack>/<fighter>/skins.json` (`motech.skins/1`) lists the looks of a fighter beside his first one, numbered from 1 in its order. A look
has a model and a portrait, and shares the rig, the clips, the ragdoll and the gib sheet. The bounds of that sheet hold every look, and the check of a pack fits it to each.

Danielle, Joseph, Joshua and Adon of `turok3` wear their bodies of the story, which hold 1357 to 1711 triangles where those of the matches
hold 219 to 268. `src/games/turok3/scenes.c` lays them on the 17 joints of a match, so the clips, the weapon hold and the sounds stay those of
the matches. Face, hair and finger joints fold onto the head and the hands, and the hands close. A braid or a tail does
not count for the frame of a portrait.

| Fighter | First look | Its own clips | Further looks |
|---|---|---|---|
| Danielle | object 519, 1711 triangles | 16 | `civilian` 520, 1494 triangles, and `classic` |
| Joseph | object 541, 1607 triangles | 11 | `civilian` 521, 1420 triangles, and `classic` |
| Joshua | object 529, 1357 triangles | 9 | `classic` |
| Adon | object 513, 1691 triangles | 20 | `dark` 571, 1662 triangles, and `classic` |

The clips of these objects play scenes. The 19 clips of a match, object 7, are the set that the fighters keep.

`classic` is the body of the matches. The story holds these bodies more than once: 542 and 543 are Adon and Danielle again, 523 and 528 are Joseph
and Joshua with a pistol in the hand, and 524 is Joseph with his chest on the pelvis. The pack takes none of those.

Ten more fighters of `turok3` and six of `turok2` wear the body that the story fights or shows, with `classic` beside it. Their skeletons have
a hunch, a snout or legs of a beast, so `src/core/swing.c` lays each bone on the same bone of the fighter by itself. The table of a game
names the joints: `TUROK3_ENEMIES` in `src/games/turok3/scenes.c` and `TUROK2_STORY` in `src/games/turok2/character.c`. Jaws, claws, tails and
fingers ride on the joint above them. A weapon modelled into the hand is left out, since a fighter holds one of the match.
Each palm lies where that of the match body does, so the weapon hold stays as it is.

| Pack | Fighter | Object | Triangles | In a match |
|---|---|---|---|---|
| `turok3` | Spawn | 687 without its cannon | 533 | 219 |
| `turok3` | Spawn Grunt | 688 without its blade | 494 | 248 |
| `turok3` | Guard | 690 | 449 | 248 |
| `turok3` | Warrior | 707 | 468 | 244 |
| `turok3` | Ancient | 679 | 517 | 248 |
| `turok3` | Legionnaire | 684 | 562 | 249 |
| `turok3` | Magmite | 685 | 514 | 250 |
| `turok3` | Lost One | 680 without its wrist blades | 438 | 248 |
| `turok3` | Infestoid | 696 | 615 | 268 |
| `turok3` | SWAT | 703 | 430 | 260 |
| `turok2` | Turok | 80 | 1472 | 234 |
| `turok2` | Adon | 323 | 1356 | 262 |
| `turok2` | Flesh Eater | 110 without its cannon | 517 | 224 |
| `turok2` | Purr Lin | 118 without its sword | 562 | 226 |
| `turok2` | End Trail | 103 | 528 | 230 |
| `turok2` | Fireborn | 107 | 494 | 218 |

No body of the story was found for the Scientist and the Slave of `turok3`. Gant, Iggy, the Campaigner and Telset of `turok2` stay on the
bodies of the matches as well.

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
