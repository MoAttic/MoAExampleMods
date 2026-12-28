# The turok1 pack

## The arenas

The first game has no multiplayer. Its cartridge holds 51 level archives. The pack takes the hub of Level 1 and the closed rooms that
a warp of a level ending in 998 or 999 leads into. The number of a boss room is that of the level whose warp leads into it.

| Arena | Archive | What it is |
| --- | --- | --- |
| `l01` | 4 | the hub of Level 1 |
| `l01-pools` | 4 | its largest pool with the ground around it, cut out by a box |
| `l03-boss` | 48 | the boss room of Level 3 |
| `l05-boss` | 49 | the boss room of Level 5 |
| `l08-boss` | 3 | a boss room of Level 8 |
| `l08-final` | 0 | the last room of Level 8 |

The archives 42 to 46 and 50 hold at most 15 triangles of ground and are no arenas.

## A new arena

Each level of the game has its own file in `src/games/turok1/arenas/`, `l01.inc` to `l08.inc`. A new arena is one row in the file of its
level, and the compiler counts the rows:

```c
ARENA("l05-nave", "Catacombs Nave", 12, CUT(-1100, -5660, 1900, -2660), 120)
```

- **Cut** is `WHOLE`, or `CUT(x0, z0, x1, z1)` in source units.
- **Island** is the number of a pickup of the archive on the ground of the navmesh, or -1. It has to lie in the cut.
- The arenas of one archive stand together in the file.
- **Song**: the arena plays the one that most regions of its archive name. The gain of each song that a story level names is in `turok1.c`.

The lists of `level.json` hold only what stands in the cut, so an overlay counts its placements from there and not from the archive.

## A cut

The ground ends at the sides of the box. A wall stands on each side that the archive goes on beyond. It is solid and drawn, and it shows the
picture that most upright scenery of the arena shows. It rises 12 m over the highest ground within 40 m of its side. A wall that comes close
to one of the level looks best, so move a side there first. Scenery that only reaches into the box is drawn too.

## The size

A unit is 0.04 m. The player of the game, actor 549, has a collision radius of 20.48 units and is drawn 89 units tall. A fighter of
Rage Wars has a radius of 40.96 units and stands 184.32, at 0.02 m a unit.

## The faces to climb

A walked triangle with the flag 8 joins two floors over a steep face. The ROM marks the ones to climb with the flag `0x10`. A navmesh takes a ladder over such a face when it finds a floor at both ends.

## The machines

Doors, lifts, bars and portals are instances and not scenery. The half word at byte 2 of an instance is its type.

| Type | What it is | Byte 78 of its actor row |
| --- | --- | --- |
| 300 | a door, and the switch in the floor | seconds that it stays open |
| 303 | a slab that hangs over its opening | seconds that it stays down |
| 310 | a mover: a lift, a bar or a bridge | its way in counts of 51.2 units (2.048 m) |
| 311 | a fine mover | its way in counts of 10.24 units (0.4096 m) |
| 317 | a portal | not used |
| 321 | a gate | not used |

The meaning of byte 78 was read from the code of the cartridge. The function at `0x8008f360` multiplies it for a mover, and `0x8008fc3c`
turns it into a timer for a slab. The decks of the archives 20 to 24 prove the unit: each of them meets the floor at its far stop
within a step. Byte 74 is the seconds of the way and the half word at byte 66 the seconds of the wait.

- **Lifts** are movers with a floor beside both stops. In an arena with an island both stops lie on it, since the navmesh needs them. The
  pedestal in the pit of `l03-boss` rises to 2.7 m from the rim, too far to step off, so it rests and is no lift. Type 303 is no lift. Only the six slabs of archive 3 draw anything, and the 23 others
  hold an effect.
- **Doors** that would part the arena stand open, and so does a bar that sinks out of the way. All else stands at rest. What
  still closes a way there is solid.
- **Bridges** that carry the walked ground at their far stop stand there.
- **Switches** and **warps** have no field in `level.json`. A switch is drawn and does nothing, and a warp is only a start.

An instance with the seconds and the way 100 is one that the game never moves.

## Floors that hurt or kill

The word at byte 52 of a region info says what its ground does.

- **`0x80000`** takes the health at byte 64 in each span of seconds at byte 48. The game knows harm only in water, so the floor lies under a
  layer of 0.38 m with that damage.
- **`0x400000`** marks lava and takes no health by itself. A region with this bit alone is an ordinary floor.
- **`0x4000`** kills. Each piece of such ground has a point in `nav` of `level.json`. The seeds of the arena name each of them under `kill`, as
  `{"list": "nav", "number": 0}`, and get a kill box there. The build refuses seeds that leave out one within the bounds of the navmesh, and
  more than the 32 kill boxes that the game holds. A cut gives a large arena fewer of them.
