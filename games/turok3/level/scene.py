"""From source space to the level: placements, the drawn glTF file, collision files and lift decks.

A level is in metres, y up and right handed. The source world is left handed, so its z turns over. An object is z up,
and the game places it with its y and z swapped. The two mirrors together are a turn, so the winding of a face stays.
"""

import math
import struct
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.files import INDICES, Glb
from core.n64gfx import Batch, Corner
from games.turok3.level.rom import Instance, Static, Triangle, Vec

METRES = 0.02
STEP = 0.6144  # metres that the game steps up or down
BESIDE = 1.0  # metres outside the footprint of a lift where its floors are looked for
LARGEST_CLUSTER = 65536  # vertices, the most that the game loads as one model
Matrix = list[list[float]]  # three rows of four: object units to metres


def metres(position: Vec) -> Vec:
    return position[0] * METRES, position[1] * METRES, -position[2] * METRES


def rounded(values: Vec) -> list[float]:
    return [round(v, 4) + 0.0 for v in values]


def heading(yaw: int) -> float:
    """The yaw of an instance in the level: about +y, 0 faces +z."""
    return round(-yaw * math.pi / 32767, 5) + 0.0


def quat_rows(quat: tuple[float, ...]) -> list[list[float]]:
    x, y, z, w = quat
    n = 2 / (x * x + y * y + z * z + w * w)
    return [
        [1 - n * (y * y + z * z), n * (x * y - z * w), n * (x * z + y * w)],
        [n * (x * y + z * w), 1 - n * (x * x + z * z), n * (y * z - x * w)],
        [n * (x * z - y * w), n * (y * z + x * w), 1 - n * (x * x + y * y)],
    ]


def placement(thing: Static | Instance) -> Matrix:
    if isinstance(thing, Static):
        turn = quat_rows(thing.quat)
    else:
        half = thing.yaw * math.pi / 32767 / 2
        turn = quat_rows((0.0, math.sin(half), 0.0, math.cos(half)))
    sx, sy, sz = thing.scale
    rows = [[turn[r][0] * sx, turn[r][2] * sz, turn[r][1] * sy, thing.position[r]] for r in range(3)]
    return [[v * METRES * (-1 if r == 2 else 1) for v in row] for r, row in enumerate(rows)]


def apply(matrix: Matrix, point: Vec) -> Vec:
    x, y, z = (row[0] * point[0] + row[1] * point[1] + row[2] * point[2] + row[3] for row in matrix)
    return x, y, z


def fits(thing: Static, batches: list[Batch]) -> bool:
    """Whether the placed mesh fills the bounds that the row stores. This proves the row and the placement."""
    matrix = placement(thing)
    origin = metres(thing.position)
    cloud = [apply(matrix, c.position) for batch in batches for c in batch.corners]
    if not cloud:
        return False
    around = [[(p[k] - origin[k]) / METRES * (-1 if k == 2 else 1) for p in cloud] for k in range(3)]
    found = [min(v) for v in around] + [max(v) for v in around]
    # A cut float is off by up to one part in 128, and mesh points are whole numbers.
    return all(abs(a - b) <= abs(b) / 100 + 3 for a, b in zip(found, thing.bounds, strict=True))


def normal(a: Vec, b: Vec, c: Vec) -> Vec:
    """Its length is twice the area, and it points to the side that sees a, b, c turn counter clockwise."""
    u, v = [b[k] - a[k] for k in range(3)], [c[k] - a[k] for k in range(3)]
    return u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]


def unit_normals(batch: Batch) -> list[float]:
    """The stored normals. A vertex that stores none takes the normal of its first face with an area. A vertex whose
    faces all have no area draws nothing, so no light ever reads its normal, and it gets the up axis of its object."""
    facing: dict[int, Vec] = {}
    for face in batch.faces:
        across = normal(*(batch.corners[i].position for i in face))
        if math.hypot(*across):
            for i in face:
                facing.setdefault(i, across)
    out: list[float] = []
    for i, corner in enumerate(batch.corners):
        value: Vec = corner.normal
        if not math.hypot(*value):
            value = facing.get(i, (0, 0, 1))
        length = math.hypot(*value)
        out += [v / length for v in value]
    return out


@dataclass(frozen=True)
class Picture:
    paths: list[str]
    width: int
    height: int
    cutout: bool


@dataclass(frozen=True)
class Placed:
    object: int
    matrix: Matrix
    batches: list[Batch]
    node: str | None = None  # the name of a node that the game moves, which joins no cluster


def level_glb(placements: list[Placed], pictures: dict[int, Picture]) -> bytes:
    """One mesh for each source object and one node for each placement, still nodes under clusters."""
    glb = Glb()
    meshes: list[dict[str, Any]] = []
    materials: list[dict[str, Any]] = []
    nodes: list[dict[str, Any]] = []
    mesh_of: dict[int, int] = {}
    material_of: dict[tuple[int | None, bool, tuple[int, ...]], int] = {}

    def material(batch: Batch) -> int:
        key = (batch.texture, batch.mirror, batch.colour)
        if key not in material_of:
            surface: dict[str, Any] = {"metallicFactor": 0, "roughnessFactor": 1}
            entry: dict[str, Any] = {"name": "plain", "pbrMetallicRoughness": surface}
            if batch.texture is None:
                surface["baseColorFactor"] = [round(v / 255, 4) for v in batch.colour]
            else:
                picture = pictures[batch.texture]
                entry["name"] = f"tex{batch.texture:04d}"
                entry["extras"] = {"image": picture.paths[0], "frames": picture.paths, "mirror_s": batch.mirror}
                if picture.cutout:
                    entry |= {"alphaMode": "MASK", "alphaCutoff": 0.5}
            material_of[key] = len(materials)
            materials.append(entry)
        return material_of[key]

    def primitive(batch: Batch) -> dict[str, Any]:
        index = material(batch)
        picture = None if batch.texture is None else pictures[batch.texture]
        width, height = (1, 1) if picture is None else (picture.width, picture.height)

        def uv(c: Corner) -> tuple[float, float]:
            return c.uv[0] / width, c.uv[1] / height

        attributes = {
            "POSITION": glb.add([v for c in batch.corners for v in c.position], "VEC3"),
            "NORMAL": glb.add(unit_normals(batch), "VEC3"),
            "TEXCOORD_0": glb.add([v for c in batch.corners for v in uv(c)], "VEC2"),
        }
        indices = glb.add([i for f in batch.faces for i in f], "SCALAR", "u32", INDICES)
        return {"attributes": attributes, "indices": indices, "material": index}

    groups: list[list[int]] = []
    moving: list[int] = []
    size = 0
    for item in sorted(placements, key=lambda p: (p.node or "", p.matrix[0][3], p.matrix[2][3], p.object)):
        if item.object not in mesh_of:
            mesh_of[item.object] = len(meshes)
            meshes.append({"name": f"object{item.object:04d}", "primitives": [primitive(b) for b in item.batches]})
        columns = [[item.matrix[r][c] for r in range(3)] + [float(c == 3)] for c in range(4)]
        node: dict[str, Any] = {"mesh": mesh_of[item.object], "matrix": [round(v, 7) + 0.0 for col in columns for v in col]}
        if item.node:
            node["name"] = item.node
            moving.append(len(nodes))
        else:
            count = sum(len(b.corners) for b in item.batches)
            if not groups or size + count > LARGEST_CLUSTER:
                groups.append([])
                size = 0
            groups[-1].append(len(nodes))
            size += count
        nodes.append(node)
    roots = list(moving)
    for number, children in enumerate(groups):
        roots.append(len(nodes))
        nodes.append({"name": f"cluster{number:03d}", "children": children})
    return glb.finish(scene=0, scenes=[{"nodes": roots}], nodes=nodes, meshes=meshes, materials=materials)


def mtlm(triangles: list[tuple[Triangle, int]]) -> bytes:
    """`MTLM` bytes of triangles that are in metres, with their surface numbers."""
    number: dict[Vec, int] = {}
    faces = [[number.setdefault(point, len(number)) for point in triangle] for triangle, _ in triangles]
    body = bytearray(struct.pack("<4sIII", b"MTLM", 1, len(number), len(triangles)))
    for point in number:
        body += struct.pack("<3f", *point)
    for face in faces:
        body += struct.pack("<3I", *face)
    for _, surface in triangles:
        body += struct.pack("<H", surface)
    return bytes(body + bytes(-len(body) % 4))


def faces_up(triangle: Triangle) -> bool:
    across = normal(*triangle)
    length = math.hypot(*across)
    return bool(length) and across[1] / length > 0.7


def over(triangle: Triangle, x: float, z: float) -> float | None:
    """The height of the triangle at x and z, or None when it does not reach there."""
    a, b, c = triangle
    d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
    if not d:
        return None
    u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d
    v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d
    if min(u, v, 1 - u - v) < -1e-4:
        return None
    return u * a[1] + v * b[1] + (1 - u - v) * c[1]


def floor_beside(floors: list[Triangle], lift: list[Triangle], height: float) -> bool:
    """Whether a floor within one step of `height` lies beside the footprint of the lift."""
    xs, zs = [p[0] for t in lift for p in t], [p[2] for t in lift for p in t]
    low_x, high_x, low_z, high_z = min(xs) - BESIDE, max(xs) + BESIDE, min(zs) - BESIDE, max(zs) + BESIDE
    ring = []
    for i in range(21):
        x, z = low_x + i * (high_x - low_x) / 20, low_z + i * (high_z - low_z) / 20
        ring += [(x, low_z), (x, high_z), (low_x, z), (high_x, z)]
    return any((h := over(t, x, z)) is not None and abs(h - height) <= STEP for x, z in ring for t in floors)


def deck(triangles: list[Triangle]) -> Vec:
    """The middle of the top of a lift: the highest level with at least half the area of the largest level that faces up."""
    levels: dict[float, list[tuple[float, Triangle]]] = {}
    for triangle in triangles:
        across = normal(*triangle)
        length = math.hypot(*across)
        if length and across[1] / length > 0.9:
            levels.setdefault(round(sum(p[1] for p in triangle) / 3, 2), []).append((length / 2, triangle))
    if not levels:
        raise SourceError("a lift has no face to stand on")
    areas = {height: sum(area for area, _ in found) for height, found in levels.items()}
    top = max(height for height, area in areas.items() if area >= max(areas.values()) / 2)
    points = [p for _, triangle in levels[top] for p in triangle]
    low, high = [min(p[k] for p in points) for k in range(3)], [max(p[k] for p in points) for k in range(3)]
    return (low[0] + high[0]) / 2, top, (low[2] + high[2]) / 2
