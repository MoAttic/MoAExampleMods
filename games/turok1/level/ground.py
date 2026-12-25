"""The walked level: the collision mesh, its water surfaces and the cut that makes the swimming arena.

Turok 1 only: the triangle layout, water flag 1, the water height at byte 32 of a 72 byte region info, and that the
stored corner order already faces outward. The pool cut names island 0 of archive 4.
"""

import struct

from core import SourceError
from games.turok1.level.rom import NONE, Level
from games.turok1.level.scene import METRES

WET = 1  # flag of a triangle under water
MARGIN = 1500.0  # source units (30 m) of shore that the swimming arena keeps around its pool

Box = tuple[float, float, float, float]  # low x, low z, high x, high z


def connected(level: Level, seed: int, among: set[int]) -> set[int]:
    """The triangles that neighbour links reach from the seed without leaving `among`."""
    found, stack = {seed}, [seed]
    while stack:
        for other in level.triangles[stack.pop()][5:8]:
            if other != NONE and other in among and other not in found:
                found.add(other)
                stack.append(other)
    return found


def xz_box(level: Level, chosen: set[int]) -> Box:
    points = [level.vertices[v] for i in chosen for v in level.triangles[i][2:5]]
    xs, zs = [p[0] for p in points], [p[2] for p in points]
    return min(xs), min(zs), max(xs), max(zs)


def overlaps(a: Box, b: Box) -> bool:
    return a[0] <= b[2] and b[0] <= a[2] and a[1] <= b[3] and b[1] <= a[3]


def pools(level: Level) -> tuple[set[int], Box]:
    """The swimming arena: the largest pool of island 0, the island around it within MARGIN, and that box."""
    everything = set(range(len(level.triangles)))
    island = connected(level, 0, everything)
    wet = {i for i in island if level.triangles[i][1] & WET}
    best: set[int] = set()
    seen: set[int] = set()
    for seed in sorted(wet):
        if seed not in seen:
            pool = connected(level, seed, wet)
            seen |= pool
            best = pool if len(pool) > len(best) else best
    if not best:
        raise SourceError("island 0 holds no water")
    low_x, low_z, high_x, high_z = xz_box(level, best)
    box = (low_x - MARGIN, low_z - MARGIN, high_x + MARGIN, high_z + MARGIN)
    return {i for i in island if overlaps(xz_box(level, {i}), box)}, box


def water_height(level: Level, triangle: int) -> float | None:
    """The height in source units of the water over a triangle with the water flag, else None. A dry region on a shore
    may name the height of its pool, so the flag alone says what is wet."""
    info, flags, *corners = level.triangles[triangle][:5]
    if not flags & WET:
        return None
    height: float = struct.unpack_from(">f", level.infos[info], 32)[0]
    if height <= min(level.vertices[v][1] for v in corners):
        raise SourceError(f"triangle {triangle} carries the water flag and no water above its floor")
    return height


def collision(level: Level, chosen: set[int]) -> tuple[bytes, list[dict[str, object]]]:
    """`MTLM` bytes in metres and the surfaces they number. Surface 0 is dry, the others one for each water height."""
    order = sorted(chosen)
    heights = {i: water_height(level, i) for i in order}
    levels = sorted({h for h in heights.values() if h is not None})
    surfaces: list[dict[str, object]] = [{"solid": True}]
    surfaces += [{"solid": True, "water_y": round(h * METRES, 4)} for h in levels]
    used = sorted({v for i in order for v in level.triangles[i][2:5]})
    number = {v: n for n, v in enumerate(used)}
    body = bytearray(struct.pack("<4sIII", b"MTLM", 1, len(used), len(order)))
    for v in used:
        body += struct.pack("<3f", *(c * METRES for c in level.vertices[v]))
    for i in order:
        body += struct.pack("<3I", *(number[v] for v in level.triangles[i][2:5]))
    for i in order:
        height = heights[i]
        body += struct.pack("<H", 0 if height is None else 1 + levels.index(height))
    return bytes(body + bytes(-len(body) % 4)), surfaces
