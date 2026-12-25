"""Measures on your own cartridge the conventions that the converter uses: python3 -m games.turok1.level.proof <image>

Each row of scenery stores its own box, so every other reading of turns, signs and rotation can be counted against it.
"""

import dataclasses
import struct
import sys
from collections.abc import Sequence
from pathlib import Path

from core.image import load_n64
from core.sets import plain
from games.turok1.level import ARCHIVE
from games.turok1.level.model import read_batch
from games.turok1.level.rom import OBJECTS, Cart, Level, Placement, kids, read_level
from games.turok1.level.scene import METRES, Library, quaternion, rotation

SLACK = 10.3  # one step of the signed byte boxes of compact rows
TUROK = 482  # the player character, placed as the first instance


def fits(library: Library, place: Placement) -> bool:
    points = [p for batch in library.object(place.obj)[0] for p in batch.positions]
    turn = rotation(place)
    for axis in range(3):
        values = [sum(turn[axis][k] * point[k] * place.scale[k] for k in range(3)) for point in points]
        if abs(min(values) - place.bounds[axis]) > SLACK or abs(max(values) - place.bounds[axis + 3]) > SLACK:
            return False
    return True


def reversed_turn(place: Placement) -> Placement:
    """The other direction: quarter turns backwards, the quaternion conjugated."""
    if place.turns is not None:
        return dataclasses.replace(place, turns=-place.turns % 4)
    x, y, z, w = place.quat
    return dataclasses.replace(place, quat=(-x, -y, -z, w))


def quarter_turns(library: Library, level: Level) -> dict[str, tuple[int, int, int]]:
    """For each row kind: rows the two directions tell apart, those that fit ours and those that fit the reverse."""
    out = {}
    for name, is_compact in (("compact", True), ("static", False)):
        told = [
            p for p in level.placements
            if (p.turns is not None) == is_compact and library.object(p.obj)[0]
            and fits(library, p) != fits(library, reversed_turn(p))
        ]
        ours = sum(fits(library, p) for p in told)
        out[name] = (len(told), ours, len(told) - ours)
    return out


def signs(level: Level) -> dict[tuple[int, int], float]:
    """Median distance in metres from compact rows to the triangle they name, for each reading of the two sign bits."""
    out = {}
    for sx, sz in ((1, 1), (-1, 1), (1, -1), (-1, -1)):
        far = []
        for p in level.placements:
            if p.turns is not None and p.region < len(level.triangles):
                corners = [level.vertices[v] for v in level.triangles[p.region][2:5]]
                centre = [sum(c[a] for c in corners) / 3 for a in (0, 2)]
                far.append(((sx * p.position[0] - centre[0]) ** 2 + (sz * p.position[2] - centre[1]) ** 2) ** 0.5)
        out[sx, sz] = round(sorted(far)[len(far) // 2] * METRES, 1)
    return out


def face_normal(a: Sequence[float], b: Sequence[float], c: Sequence[float]) -> tuple[float, float, float]:
    """The right handed normal of the triangle a, b, c."""
    u, v = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
    return u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]


def winding(library: Library, level: Level) -> tuple[int, int, int, int]:
    """Scenery triangles whose right handed face normal agrees with their stored normals, of all of them. Then floor
    triangles of the collision mesh that face up, of all flat ones. Both hold only in a right handed reading."""
    agree = total = 0
    for obj in sorted({p.obj for p in level.placements}):
        for batch in library.object(obj)[0]:
            for face in batch.faces:
                cross = face_normal(*(batch.positions[i] for i in face))
                if any(cross):
                    total += 1
                    agree += sum(cross[k] * batch.normals[i][k] for i in face for k in range(3)) > 0
    up = flat = 0
    for triangle in level.triangles:
        normal = face_normal(*(level.vertices[n] for n in triangle[2:5]))
        if abs(normal[1]) > 0.9 * sum(x * x for x in normal) ** 0.5 > 0:
            flat += 1
            up += normal[1] > 0
    return agree, total, up, flat


def standing_height(cart: Cart, index: int) -> float:
    """The z extent, in vertex units, of a rigged object in the start pose of its first clip. Rigs are z up."""
    parts = kids(cart.member(OBJECTS, index)[0])
    nodes = [kids(node) for node in kids(kids(parts[1])[1])]
    pose = kids(kids(parts[2])[0])[2]  # for each node an offset from its parent and a starting rotation
    lists = [plain(node[0]) for node in nodes]
    children = [struct.unpack_from(f">{int.from_bytes(raw[4:8], 'big')}I", raw, 8) for raw in lists]
    heights: list[float] = []

    def walk(node: int, turn: list[list[float]], at: list[float]) -> None:
        *offset, x, y, z, w = struct.unpack_from(">3f4h", pose, 8 + 20 * node)
        at = [at[r] + sum(turn[r][k] * offset[k] for k in range(3)) for r in range(3)]
        local = quaternion((x, y, z, w))
        turn = [[sum(turn[r][k] * local[k][c] for k in range(3)) for c in range(3)] for r in range(3)]
        details = kids(nodes[node][2])
        for batch in kids(details[0]) if details else []:
            heights.extend(at[2] + sum(turn[2][k] * p[k] for k in range(3)) for p in read_batch(batch).positions)
        for child in children[node]:
            walk(child, turn, at)

    root = next(n for n in range(len(nodes)) if not any(n in c for c in children))
    walk(root, [[1, 0, 0], [0, 1, 0], [0, 0, 1]], [0, 0, 0])
    return max(heights) - min(heights)


def main() -> None:
    cart = Cart(load_n64(Path(sys.argv[1])))
    library, level = Library(cart, "turok1"), read_level(cart, ARCHIVE)
    print("turn direction (rows told apart, fit ours, fit reverse):", quarter_turns(library, level))
    print("sign bits, median metres to the named triangle:", signs(level))
    print("winding (agree, triangles, floors up, flat floors):", winding(library, level))
    height = standing_height(cart, TUROK)
    placed = [round(height * i["scale"][1] * METRES, 2) for i in level.instances if i["object"] == TUROK]
    print(f"the player stands {round(height, 1)} units tall, metres as placed:", placed)


if __name__ == "__main__":
    main()
