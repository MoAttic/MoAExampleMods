"""What goes into Recast, made from `collision.bin` and the surfaces of `level.json`, and the links between its parts."""

import itertools
import math
import struct
from typing import Any

from bake.navmesh import DIVE, DROP, JUMP, LIFT, SHORE, SWIM, WALK, Link, Mesh, Point, nearest
from core import SourceError

Triangle = tuple[Point, Point, Point]
SPACING = 4.0  # metres between two links of one kind that join the same parts


Soup = tuple[list[Point], list[tuple[int, ...]], list[float | None]]


def read_collision(data: bytes, surfaces: list[dict[str, Any]]) -> Soup:
    """Vertices, triangles and the water height over each triangle, from `MTLM` version 1."""
    magic, version, nv, nt = struct.unpack_from("<4sIII", data)
    if (magic, version) != (b"MTLM", 1) or len(data) < 16 + 12 * nv + 14 * nt:
        raise SourceError("collision.bin: no whole MTLM of version 1")
    verts: list[Point] = [struct.unpack_from("<3f", data, 16 + 12 * i) for i in range(nv)]
    tris = [struct.unpack_from("<3I", data, 16 + 12 * nv + 12 * i) for i in range(nt)]
    numbers = struct.unpack_from(f"<{nt}H", data, 16 + 12 * nv + 12 * nt)
    if any(n >= len(surfaces) for n in numbers):
        raise SourceError("collision.bin names a surface that level.json does not hold, so its water height is unknown")
    return verts, tris, [surfaces[n].get("water_y") for n in numbers]


def height_at(triangle: Triangle, point: Point) -> float | None:
    """The height of the triangle straight under or over the point, None where it does not reach."""
    a, b, c = triangle
    det = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
    if abs(det) <= 1e-9:
        return None
    u = ((b[2] - c[2]) * (point[0] - c[0]) + (c[0] - b[0]) * (point[2] - c[2])) / det
    v = ((c[2] - a[2]) * (point[0] - c[0]) + (a[0] - c[0]) * (point[2] - c[2])) / det
    return u * a[1] + v * b[1] + (1 - u - v) * c[1] if min(u, v, 1 - u - v) >= -0.01 else None


def island(verts: list[Point], tris: list[tuple[int, ...]], seed: Point) -> list[int]:
    """The triangles joined by shared vertices to the floor triangle under the seed."""
    below = []
    for number, t in enumerate(tris):
        height = height_at((verts[t[0]], verts[t[1]], verts[t[2]]), seed)
        if height is not None and -0.5 <= seed[1] - height <= 2.0:
            below.append((abs(seed[1] - height), number))
    if not below:
        raise SourceError("no floor lies under the island seed")
    found, chosen = set(tris[min(below)[1]]), set[int]()
    grew = True
    while grew:
        grew = False
        for number, t in enumerate(tris):
            if number not in chosen and found & set(t):
                chosen.add(number)
                found |= set(t)
                grew = True
    return sorted(chosen)


def clip(corners: list[Point], height: float, below: bool) -> list[Point]:
    """The part of a polygon under or over a height."""
    out: list[Point] = []
    for a, b in zip(corners, corners[1:] + corners[:1], strict=True):
        inside_a, inside_b = (a[1] <= height) == below, (b[1] <= height) == below
        if inside_a:
            out.append(a)
        if inside_a != inside_b:
            t = (height - a[1]) / (b[1] - a[1])
            out.append((a[0] + t * (b[0] - a[0]), height, a[2] + t * (b[2] - a[2])))
    return out


def fan(corners: list[Point]) -> list[Triangle]:
    return [(corners[0], b, c) for b, c in itertools.pairwise(corners[1:])]


def is_floor(triangle: Triangle, slope: float) -> bool:
    """True where the face looks up and is no steeper than the slope in degrees."""
    a, b, c = triangle
    u, v = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
    normal = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    return normal[1] > math.cos(math.radians(slope)) * math.hypot(*normal)


def areas(triangles: list[Triangle], water: list[float | None], settings: dict[str, float]) -> list[tuple[Triangle, int]]:
    """Each triangle with its area: 0 wall, 1 walk, 2 swim. Every wet triangle gets the water surface over its part
    below the swim line, so a wall under water leaves no slot in it. Floor there becomes bed that nobody walks, and a
    wall stays whole. The swim depth is under the climb, so shallow floor and water surface join by themselves."""
    out: list[tuple[Triangle, int]] = []
    for triangle, height in zip(triangles, water, strict=True):
        floor = is_floor(triangle, settings["slope"])
        if height is None:
            out.append((triangle, WALK if floor else 0))
            continue
        if floor and height <= min(p[1] for p in triangle):
            raise SourceError(f"a wet floor triangle at {triangle[0]} has no water above it")
        line = height - settings["swim_depth"]
        deep = clip(list(triangle), line, below=True)
        if floor:
            out += [(t, WALK) for t in fan(clip(list(triangle), line, below=False))]
            out += [(t, 0) for t in fan(deep)]
        else:
            out.append((triangle, 0))
        out += [(t, SWIM) for t in fan([(p[0], height, p[2]) for p in deep])]
    return out


def blocked(start: Point, end: Point, triangles: list[Triangle]) -> bool:
    """True where the straight line crosses a triangle (Moller and Trumbore)."""
    ray = [end[k] - start[k] for k in range(3)]

    def cross(a: list[float], b: list[float]) -> list[float]:
        return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]

    def dot(a: list[float], b: list[float]) -> float:
        return sum(x * y for x, y in zip(a, b, strict=True))

    for a, b, c in triangles:
        u, v = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
        p = cross(ray, v)
        det = dot(u, p)
        if abs(det) < 1e-9:
            continue
        s = [start[k] - a[k] for k in range(3)]
        q = cross(s, u)
        first, second = dot(s, p) / det, dot(ray, q) / det
        if first >= 0 and second >= 0 and first + second <= 1 and 0 < dot(v, q) / det < 1:
            return True
    return False


def dive_opens(high: Point, low: Point, walls: list[Triangle], agent: float) -> bool:
    """True where a swimmer gets under water from one surface to a higher one: the opening from the higher of the two
    floors to the lower surface takes the agent, and nothing crosses the line through its middle."""
    floors = []
    for end in (high, low):
        under = [h for t in walls if (h := height_at(t, end)) is not None and h < low[1] - 0.01]
        if not under:
            return False
        floors.append(max(under))
    if low[1] - max(floors) < agent:
        return False
    middle = (low[1] + max(floors)) / 2
    return not blocked((high[0], middle, high[2]), (low[0], middle, low[2]), walls)


def lift_link(mesh: Mesh, stops: list[list[float]], deck: bytes, walls: list[Triangle], settings: dict[str, float]) -> Link:
    """The off mesh link of a lift. A stop is the middle of the deck, which is no floor of the navmesh, so each end is
    the nearest floor beside the deck at the height of that stop. `deck` is the MTLM of the lift at its place of rest."""
    verts = read_collision(deck, [{"solid": True}])[0]
    reach = max(math.hypot(v[0] - stops[0][0], v[2] - stops[0][2]) for v in verts) + 2 * settings["radius"]
    ends = []
    for x, y, z in stops:
        found = []
        for poly in mesh.polys:
            away, at = nearest(poly, (x, y, z))
            level = away <= reach and abs(at[1] - y) <= settings["climb"]
            if level and not blocked((x, y + 1, z), (at[0], at[1] + 1, at[2]), walls):  # one metre over deck and floor
                found.append((away, at))
        if not found:
            raise SourceError(f"a lift has no floor beside its deck at the stop {[x, y, z]}")
        ends.append(min(found)[1])
    return Link(ends[0], ends[1], LIFT, True)


def parts(mesh: Mesh) -> list[int]:
    """For each polygon the number of its part, joined over shared edges."""
    out = [-1] * len(mesh.polys)
    for seed in range(len(out)):
        stack = [seed] if out[seed] < 0 else []
        while stack:
            number = stack.pop()
            out[number] = seed
            stack += [n for n in mesh.polys[number].neighbours if n >= 0 and out[n] < 0]
    return out


def links(mesh: Mesh, walls: list[Triangle], settings: dict[str, float]) -> list[Link]:
    """Shore links between open edges of water and floor, jumps and drops between separate floors, and dives between
    separate water surfaces of different height."""
    of, reach = parts(mesh), 2 * settings["radius"] + 1.0
    edges = []
    for number, poly in enumerate(mesh.polys):
        for i, other in enumerate(poly.neighbours):
            a, b = poly.verts[i], poly.verts[(i + 1) % len(poly.verts)]
            if other < 0:
                edges.append((((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2), poly.area, of[number]))
    found = []
    for i, (a, area_a, part_a) in enumerate(edges):
        for b, area_b, part_b in edges[i + 1 :]:
            away = math.hypot(a[0] - b[0], a[2] - b[2])
            if away > reach:
                continue
            (start, first), (end, second) = sorted([(a, part_a), (b, part_b)], key=lambda e: -e[0][1])
            rise = start[1] - end[1]
            if area_a == area_b == SWIM:
                apart = part_a != part_b and rise > settings["climb"]
                kind = DIVE if apart and dive_opens(start, end, walls, settings["height"]) else None
            elif SWIM in (area_a, area_b):
                wet_is_high = (a if area_a == SWIM else b) == start and rise > 0.5
                kind = None if wet_is_high or rise > settings["jump"] else SHORE
            elif part_a == part_b or rise > settings["drop"]:
                kind = None
            else:
                kind = JUMP if rise <= settings["jump"] else DROP
            if kind:
                found.append((away, rise, kind, (first, second), start, end))
    out: list[tuple[Link, tuple[int, int]]] = []
    for _, _, kind, pair, start, end in sorted(found):
        if any(k.kind == kind and p == pair and math.dist(k.start, start) < SPACING for k, p in out):
            continue
        top = start[1] + 0.5
        if kind == DIVE or not blocked((start[0], top, start[2]), (end[0], top, end[2]), walls):  # a dive is checked
            out.append((Link(start, end, kind, kind != DROP), pair))
    return [link for link, _ in out]
