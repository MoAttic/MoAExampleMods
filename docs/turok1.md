# The turok1 pack

## The arenas

The first game has no multiplayer. Its cartridge holds 51 level archives. The pack takes the hub of Level 1 and the closed rooms that
a warp of a level ending in 998 or 999 leads into. The number of a boss room is that of the level whose warp leads into it.

| Arena | Archive | What it is |
| --- | --- | --- |
| `l01` | 4 | the hub of Level 1 |
| `l01-pools` | 4 | its largest pool with the ground around it |
| `l02-boss` | 48 | the boss room of Level 2 |
| `l04-boss` | 49 | the boss room of Level 4 |
| `l08-boss` | 3 | a boss room of Level 8 |
| `l08-final` | 0 | the last room of Level 8 |

The archives 42 to 46 and 50 hold at most 15 triangles of ground and are no arenas.

## The size

A unit is 0.04 m. The player of the game, actor 549, has a collision radius of 20.48 units and is drawn 89 units tall. A fighter of
Rage Wars has a radius of 40.96 units and stands 184.32, at 0.02 m a unit.

## The faces to climb

A walked triangle with the flag 8 joins two floors over a steep face. The game draws vines on those without the flags `0x200`, `0x40`
and `1`, and they are climbed. A navmesh takes a ladder over such a face when it finds a floor at both ends.
