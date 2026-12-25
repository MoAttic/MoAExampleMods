"""`navmesh.bin`: the header that N1 and MW2 read, the Detour tile after it, snapping and reach.

Little endian:

| at  | type      | holds                                                                                          |
|-----|-----------|------------------------------------------------------------------------------------------------|
| 0   | 4 bytes   | `MTNV`                                                                                         |
| 4   | u32       | version, 1                                                                                     |
| 8   | u32       | header bytes, 136                                                                              |
| 12  | 32 bytes  | SHA-256 of the `collision.bin` it was made for                                                 |
| 44  | 20 bytes  | commit of Recast and Detour                                                                    |
| 64  | 32 bytes  | SHA-256 of the bake program                                                                    |
| 96  | 9 f32     | cell, cell height, radius, height, climb, slope in degrees, jump, drop, swim depth; metres     |
| 132 | u32       | tile count, 1                                                                                  |
| 136 | per tile  | u32 size, then the data of `dtNavMesh::addTile`, size a multiple of 4                          |

Area ids of polygons: 1 walk, 2 swim. Area ids of off mesh links:

| id | link  | joins                                                                        |
|----|-------|------------------------------------------------------------------------------|
| 3  | jump  | two floors, both ways                                                        |
| 4  | drop  | a floor to a lower one, one way from its first end                           |
| 5  | shore | water and floor, both ways                                                   |
| 6  | lift  | the floor beside the deck of a lift at its two stops, both ways              |
| 7  | dive  | two water surfaces of different height, under water, both ways               |

The poly flag of an area id n is bit n - 1.
"""

import struct
from collections.abc import Iterable
from dataclasses import dataclass

from core import SourceError

MAGIC, VERSION, HEADER = b"MTNV", 1, 136
RECAST_COMMIT = "6dc1667f580357e8a2154c28b7867bea7e8ad3a7"
SETTINGS = ("cell", "cell_height", "radius", "height", "climb", "slope", "jump", "drop", "swim_depth")
WALK, SWIM, JUMP, DROP, SHORE, LIFT, DIVE = 1, 2, 3, 4, 5, 6, 7
DETOUR_MAGIC, DETOUR_VERSION = 0x444E4156, 7  # "DNAV"
TILE = struct.Struct("<5iI9i3f6ff")
SIDE, DOWN, UP = 1.0, 2.0, 0.5  # snap reach in metres. UP covers voxel rounding and warps that sit 0.35 m low.

Point = tuple[float, float, float]


@dataclass(frozen=True)
class Poly:
    verts: tuple[Point, ...]
    neighbours: tuple[int, ...]  # for each edge the number of the polygon behind it, else -1
    area: int


@dataclass(frozen=True)
class Link:
    start: Point
    end: Point
    kind: int
    both: bool


@dataclass(frozen=True)
class Mesh:
    polys: list[Poly]
    links: list[Link]


def pack(tile: bytes, collision_sha256: str, program_sha256: str, settings: dict[str, float]) -> bytes:
    head = struct.pack("<4sII", MAGIC, VERSION, HEADER) + bytes.fromhex(collision_sha256 + RECAST_COMMIT + program_sha256)
    head += struct.pack("<9fI", *(settings[name] for name in SETTINGS), 1)
    return head + struct.pack("<I", len(tile)) + tile


def read_tile(tile: bytes) -> Mesh:
    """Polygons and off mesh links of one Detour tile."""
    head = TILE.unpack_from(tile)
    magic, version, polys, verts, links = head[0], head[1], head[6], head[7], head[8]
    details, detail_verts, detail_tris, nodes, cons, base = head[9:15]
    if (magic, version) != (DETOUR_MAGIC, DETOUR_VERSION):
        raise SourceError(f"the tile is no Detour tile of version {DETOUR_VERSION}")
    at = TILE.size
    points: list[Point] = [struct.unpack_from("<3f", tile, at + 12 * i) for i in range(verts)]
    at += 12 * verts
    out = []
    for i in range(base):
        row = struct.unpack_from("<I6H6HHBB", tile, at + 32 * i)
        count, area = row[14], row[15] & 0x3F
        neighbours = tuple(n - 1 if 0 < n <= base else -1 for n in row[7 : 7 + count])
        out.append(Poly(tuple(points[v] for v in row[1 : 1 + count]), neighbours, area))
    areas = [struct.unpack_from("<B", tile, at + 32 * i + 31)[0] & 0x3F for i in range(base, polys)]
    for size in (32 * polys, 12 * links, 12 * details, 12 * detail_verts, 4 * detail_tris, 16 * nodes):
        at += size + 3 & ~3
    found = []
    for i in range(cons):
        row = struct.unpack_from("<6ffHBBI", tile, at + 36 * i)
        found.append(Link(row[0:3], row[3:6], areas[row[7] - base], bool(row[8] & 1)))
    return Mesh(out, found)


def unpack(data: bytes, collision_sha256: str) -> Mesh:
    """The mesh of a `navmesh.bin` that was made for this collision file. Any other form or base is refused."""
    if len(data) < HEADER + 4 or struct.unpack_from("<4sII", data) != (MAGIC, VERSION, HEADER):
        raise SourceError("navmesh.bin: no MTNV header of version 1")
    if data[12:44].hex() != collision_sha256:
        raise SourceError("navmesh.bin was made for another collision.bin")
    tiles, size = struct.unpack_from("<II", data, HEADER - 4)
    if tiles != 1 or len(data) != HEADER + 4 + size:
        raise SourceError("navmesh.bin does not hold exactly one whole tile")
    return read_tile(data[HEADER + 4 :])


def nearest(poly: Poly, point: Point) -> tuple[float, Point]:
    """The closest place of the polygon seen from above: the sideways distance to it, and the place itself."""
    x, z = point[0], point[2]
    first = poly.verts[0]
    for b, c in zip(poly.verts[1:], poly.verts[2:], strict=False):
        det = (b[2] - c[2]) * (first[0] - c[0]) + (c[0] - b[0]) * (first[2] - c[2])
        if abs(det) > 1e-9:
            u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / det
            v = ((c[2] - first[2]) * (x - c[0]) + (first[0] - c[0]) * (z - c[2])) / det
            if min(u, v, 1 - u - v) >= -1e-6:
                return 0.0, (x, u * first[1] + v * b[1] + (1 - u - v) * c[1], z)
    best: tuple[float, Point] = (float("inf"), first)
    for a, b in zip(poly.verts, poly.verts[1:] + poly.verts[:1], strict=True):
        dx, dz = b[0] - a[0], b[2] - a[2]
        t = max(0.0, min(1.0, ((x - a[0]) * dx + (z - a[2]) * dz) / (dx * dx + dz * dz or 1.0)))
        edge = (a[0] + t * dx, a[1] + t * (b[1] - a[1]), a[2] + t * dz)
        best = min(best, (((x - edge[0]) ** 2 + (z - edge[2]) ** 2) ** 0.5, edge))
    return best


def snap(mesh: Mesh, point: Point, area: int | None = None) -> tuple[int, Point] | None:
    """The polygon and the place on it for a seed: at most SIDE sideways and DOWN below. None without such a floor."""
    found = []
    for number, poly in enumerate(mesh.polys):
        if area is not None and poly.area != area:
            continue
        away, at = nearest(poly, point)
        if away <= SIDE and -UP <= point[1] - at[1] <= DOWN:
            found.append((round(away, 3), abs(point[1] - at[1]), number, at))
    if not found:
        return None
    _, _, number, at = min(found)
    return number, at


def graph(mesh: Mesh) -> list[set[int]]:
    """For each polygon the polygons one step away, over shared edges and off mesh links."""
    out = [{n for n in poly.neighbours if n >= 0} for poly in mesh.polys]
    for link in mesh.links:
        ends = [snap(mesh, end) for end in (link.start, link.end)]
        if ends[0] is None or ends[1] is None:
            raise SourceError(f"an off mesh link ends on no polygon: {link}")
        out[ends[0][0]].add(ends[1][0])
        if link.both:
            out[ends[1][0]].add(ends[0][0])
    return out


def reached(steps: list[set[int]], seeds: Iterable[int]) -> set[int]:
    found = set(seeds)
    stack = list(found)
    while stack:
        for other in steps[stack.pop()] - found:
            found.add(other)
            stack.append(other)
    return found


def check_swim(mesh: Mesh, steps: list[set[int]]) -> None:
    """Every swim polygon has a way to a walk polygon, else a bot that falls in never comes out."""
    back: list[set[int]] = [set() for _ in steps]
    for number, others in enumerate(steps):
        for other in others:
            back[other].add(number)
    dry = reached(back, (n for n, p in enumerate(mesh.polys) if p.area == WALK))
    if stuck := [n for n, p in enumerate(mesh.polys) if p.area == SWIM and n not in dry]:
        raise SourceError(f"{len(stuck)} swim polygons have no way out, the first at {mesh.polys[stuck[0]].verts[0]}")
