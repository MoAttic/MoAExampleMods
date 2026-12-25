"""Proposes the light rigs, the fog and the camera tour of one converted level. It names no game.

    python3 -m tools.light_rig <level.json> <collision.bin> <mood.json> <out folder>

The mood is what a person decides: the authentic rig, the fog, and the colours and counts of the dynamic rig. The level
gives the places. `focus` picks the part of the level to light: "all", "water", or the number of a start, which takes the
connected piece of the collision mesh under that start. Nothing has a default. A person looks at the result in both modes.
"""

import json
import math
import struct
import sys
from dataclasses import dataclass
from itertools import pairwise
from pathlib import Path
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.schema import check, check_pack_file

Point = tuple[float, float, float]


def record(**fields: Any) -> dict[str, Any]:
    """A schema of an object that needs exactly these fields."""
    return {"type": "object", "additionalProperties": False, "required": list(fields), "properties": fields}


NUMBER: dict[str, Any] = {"type": "number"}
SIZE: dict[str, Any] = {"type": "number", "minimum": 0}
VEC3: dict[str, Any] = {"$ref": "vec3"}
SUN = record(color=VEC3, intensity=SIZE, direction=VEC3)
LAMPS = record(count={"type": "integer", "minimum": 0, "maximum": 32}, radius=SIZE, height=NUMBER, color=VEC3, intensity=SIZE,
               range=SIZE)
DYNAMIC = record(ambient=VEC3, sun=SUN, fill=SUN, lamps=LAMPS, water=record(height=NUMBER, color=VEC3, intensity=SIZE,
                                                                             range=SIZE))
ATMOSPHERE = {  # underwater is needed by a level with water, so it is checked against the level
    "type": "object", "additionalProperties": False, "required": ["fog", "sky", "sampling"],
    "properties": {"fog": {"$ref": "fog"}, "underwater": {"$ref": "fog"},
                   "sky": record(top=VEC3, horizon=VEC3), "sampling": {"type": "string"}},
}
MOOD = record(focus={}, authentic={"$ref": "rig_of_lights"}, atmosphere=ATMOSPHERE, dynamic=DYNAMIC)
KEY = record(seconds=SIZE, angle=NUMBER, radius=SIZE, height=NUMBER, aim=SIZE, look=NUMBER)
TOUR = record(focus={}, keys={"type": "array", "minItems": 2, "items": KEY})


@dataclass(frozen=True)
class Mesh:
    vertices: list[Point]
    triangles: list[tuple[int, int, int]]
    surfaces: list[int]


def read_collision(data: bytes) -> Mesh:
    """The `MTLM` file of a pack."""
    if len(data) < 16 or data[:4] != b"MTLM" or struct.unpack_from("<I", data, 4)[0] != 1:
        raise SourceError("this is no MTLM version 1 collision file")
    count, faces = struct.unpack_from("<II", data, 8)
    end = 16 + 12 * count + 14 * faces
    if not faces or len(data) < end:
        raise SourceError("the collision file is empty or cut short")
    vertices = [struct.unpack_from("<3f", data, 16 + 12 * i) for i in range(count)]
    start = 16 + 12 * count
    triangles = [struct.unpack_from("<3I", data, start + 12 * i) for i in range(faces)]
    if max(map(max, triangles)) >= count:
        raise SourceError("a triangle names no vertex")
    surfaces = list(struct.unpack_from(f"<{faces}H", data, start + 12 * faces))
    return Mesh(vertices, triangles, surfaces)


def _component(mesh: Mesh, at: Point) -> list[int]:
    """The vertices of the connected piece that holds the vertex nearest to `at`."""
    parent = list(range(len(mesh.vertices)))

    def root(i: int) -> int:
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    for a, b, c in mesh.triangles:
        parent[root(b)] = root(a)
        parent[root(c)] = root(a)
    nearest = min(range(len(mesh.vertices)), key=lambda i: math.dist(mesh.vertices[i], at))
    return [i for i in range(len(mesh.vertices)) if root(i) == root(nearest)]


@dataclass(frozen=True)
class Focus:
    centre: Point  # the middle of the box, at the median floor height
    reach: float  # half of the flat diagonal of the box


def focus(level: dict[str, Any], mesh: Mesh, choice: Any) -> Focus:
    if choice == "all":
        chosen = list(range(len(mesh.vertices)))
    elif choice == "water":
        chosen = sorted({v for t, s in zip(mesh.triangles, mesh.surfaces, strict=True)
                         if "water_y" in level["surfaces"][s] for v in t})
    else:
        starts = [s["position"] for s in level["starts"] if s["source"] == choice]
        if len(starts) != 1:
            raise SourceError(f"the level has {len(starts)} starts with the number {choice!r}")
        chosen = _component(mesh, (starts[0][0], starts[0][1], starts[0][2]))
    if not chosen:
        raise SourceError(f"the focus {choice!r} holds no vertex")
    xs, ys, zs = ([mesh.vertices[i][axis] for i in chosen] for axis in range(3))
    centre = ((min(xs) + max(xs)) / 2, sorted(ys)[len(ys) // 2], (min(zs) + max(zs)) / 2)
    return Focus(centre, math.hypot(max(xs) - min(xs), max(zs) - min(zs)) / 2)


def around(at: Focus, angle: float, radius: float, height: float) -> list[float]:
    """A place on a circle about the focus. `radius` is a part of its reach, `height` metres above its floor."""
    turn = math.radians(angle)
    return [round(at.centre[0] + math.sin(turn) * radius * at.reach, 3), round(at.centre[1] + height, 3),
            round(at.centre[2] + math.cos(turn) * radius * at.reach, 3)]


def _sun(sun: dict[str, Any], shadow: bool) -> dict[str, Any]:
    length = math.hypot(*sun["direction"])
    if not length:
        raise SourceError("a sun has no direction")
    return {"type": "directional", "color": sun["color"], "intensity": sun["intensity"], "shadow": shadow,
            "direction": [round(v / length, 5) for v in sun["direction"]]}


def _point(position: list[float], light: dict[str, Any]) -> dict[str, Any]:
    return {"type": "point", "color": light["color"], "intensity": light["intensity"], "range": light["range"],
            "shadow": False, "position": position}


def propose(level: dict[str, Any], collision: bytes, mood: dict[str, Any]) -> tuple[dict[str, Any], dict[str, Any]]:
    """lights.json and atmosphere.json: a sun with shadows, a fill, a ring of lamps and one light over each water."""
    check(mood, MOOD, "mood")
    mesh = read_collision(collision)
    at = focus(level, mesh, mood["focus"])
    dynamic, lamps, water = mood["dynamic"], mood["dynamic"]["lamps"], mood["dynamic"]["water"]
    lights = [_sun(dynamic["sun"], True), _sun(dynamic["fill"], False)]
    lights += [_point(around(at, 360 * i / lamps["count"], lamps["radius"], lamps["height"]), lamps)
               for i in range(lamps["count"])]
    wet: dict[float, list[Point]] = {}
    for triangle, surface in zip(mesh.triangles, mesh.surfaces, strict=True):
        if "water_y" in level["surfaces"][surface]:
            wet.setdefault(level["surfaces"][surface]["water_y"], []).extend(mesh.vertices[v] for v in triangle)
    if wet and "underwater" not in mood["atmosphere"]:
        raise SourceError("the level has water, and the mood has no underwater fog")
    for height, points in sorted(wet.items()):
        middle = [round(sum(p[k] for p in points) / len(points), 3) for k in (0, 2)]
        lights.append(_point([middle[0], round(height + water["height"], 3), middle[1]], water))
    rigs = {"schema": "motech.lights/1", "authentic": mood["authentic"],
            "dynamic": {"ambient": dynamic["ambient"], "lights": lights}}
    return rigs, {"schema": "motech.atmosphere/1", **mood["atmosphere"]}


def tour(level: dict[str, Any], collision: bytes, spec: dict[str, Any]) -> dict[str, Any]:
    """camera_tour.json: each key stands on a circle about the focus and looks at the same angle on the circle `aim`,
    `look` metres above the floor. Keep the two close where the fog ends soon."""
    check(spec, TOUR, "tour")
    at = focus(level, read_collision(collision), spec["focus"])
    keys = spec["keys"]
    if keys[0]["seconds"] or any(b["seconds"] <= a["seconds"] for a, b in pairwise(keys)):
        raise SourceError("the tour must start at 0 seconds and go forward")
    return {"schema": "motech.camera-tour/1", "loop": True, "keys": [
        {"seconds": k["seconds"], "position": around(at, k["angle"], k["radius"], k["height"]),
         "target": around(at, k["angle"], k["aim"], k["look"])} for k in keys]}


def main(arguments: list[str]) -> None:
    level_file, collision_file, mood_file, out = map(Path, arguments)
    level = json.loads(level_file.read_bytes())
    rigs, air = propose(level, collision_file.read_bytes(), json.loads(mood_file.read_bytes()))
    for name, value in (("lights", rigs), ("atmosphere", air)):
        data = json_bytes(value)
        check_pack_file(f"levels/proposal/level/{name}.json", data)
        (out / f"{name}.json").write_bytes(data)


if __name__ == "__main__":
    main(sys.argv[1:])
