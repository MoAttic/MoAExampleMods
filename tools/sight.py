"""What a straight line crosses: the collision mesh and the drawn mesh of a level. It names no game."""

import json
import struct
from collections.abc import Iterable

from core import SourceError

Point = tuple[float, float, float]
Triangle = tuple[Point, Point, Point]


def _cross(a: Point, b: Point) -> Point:
    return a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]


def _minus(a: Point, b: Point) -> Point:
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def _dot(a: Point, b: Point) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


class Solid:
    """Triangles with their boxes, so a line is only tried against those it can reach."""

    def __init__(self, triangles: Iterable[Triangle]) -> None:
        self.rows = [(tuple(map(min, *t)), tuple(map(max, *t)), t) for t in triangles]

    def blocks(self, start: Point, end: Point) -> bool:
        low, high = tuple(map(min, start, end)), tuple(map(max, start, end))
        ray = _minus(end, start)
        for least, most, (a, b, c) in self.rows:
            if any(least[k] > high[k] or most[k] < low[k] for k in (0, 1, 2)):
                continue
            u, v = _minus(b, a), _minus(c, a)
            p = _cross(ray, v)
            det = _dot(u, p)
            if abs(det) < 1e-9:
                continue
            s = _minus(start, a)
            q = _cross(s, u)
            first, second, at = _dot(s, p) / det, _dot(ray, q) / det, _dot(v, q) / det
            if first >= 0 and second >= 0 and first + second <= 1 and 0 < at < 1:
                return True
        return False


def drawn(glb: bytes) -> list[Triangle]:
    """The triangles of a `level.glb` in metres. A node is placed by its matrix only."""
    if glb[:4] != b"glTF":
        raise SourceError("this is no glb file")
    size = struct.unpack_from("<I", glb, 12)[0]
    document, body = json.loads(glb[20 : 20 + size]), glb[28 + size :]

    def rows(number: int) -> list[tuple[float, ...]]:
        accessor = document["accessors"][number]
        view = document["bufferViews"][accessor["bufferView"]]
        code = {5126: "f", 5125: "I", 5123: "H"}[accessor["componentType"]]
        form = "<" + code * {"SCALAR": 1, "VEC3": 3}[accessor["type"]]
        step = struct.calcsize(form)
        return [struct.unpack_from(form, body, view["byteOffset"] + step * i) for i in range(accessor["count"])]

    meshes = []
    for mesh in document["meshes"]:
        triangles = []
        for part in mesh["primitives"]:
            points = rows(part["attributes"]["POSITION"])
            index = [int(row[0]) for row in rows(part["indices"])]
            triangles += [[points[i] for i in index[k : k + 3]] for k in range(0, len(index), 3)]
        meshes.append(triangles)
    out: list[Triangle] = []
    for node in document["nodes"]:
        if {"translation", "rotation", "scale"} & set(node):
            raise SourceError("a level node is placed without a matrix")
        if "mesh" in node:
            m = node["matrix"]
            for triangle in meshes[node["mesh"]]:
                a, b, c = (
                    (m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13],
                     m[2] * x + m[6] * y + m[10] * z + m[14])
                    for x, y, z in triangle
                )
                out.append((a, b, c))
    return out
