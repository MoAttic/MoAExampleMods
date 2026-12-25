"""Proposes the light rigs, the fog and the camera tour of one converted level. It names no game.

    python3 -m tools.light_rig <level.json> <collision.bin> <mood.json> <out folder>

The mood is what a person decides: the authentic rig, the fog, and the dynamic rig. The level gives the places. A lamp and
a camera key name a source placement as `{"list": "pickups", "number": 12, "move": [x, y, z]}`, the move in metres, so
an authored file holds no place of the source. A lamp without floor below it is refused. So is a tour that flies or looks
through the collision or the drawn mesh. Nothing has a default. A person looks at the result in both modes.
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
from tools.sight import Point, Solid, drawn

DEEPEST = 30.0  # metres below a lamp in which it must find floor
SAMPLES = (0.0, 0.5)  # the parts of each leg at which the view must be free, besides the key at its end


def record(**fields: Any) -> dict[str, Any]:
    """A schema of an object that needs exactly these fields."""
    return {"type": "object", "additionalProperties": False, "required": list(fields), "properties": fields}


SIZE: dict[str, Any] = {"type": "number", "minimum": 0}
VEC3: dict[str, Any] = {"$ref": "vec3"}
SEED = record(list={"type": "string", "enum": ["starts", "pickups", "instances", "nav"]},
              number={"type": "integer", "minimum": 0}, move=VEC3)
SUN = record(color=VEC3, intensity=SIZE, direction=VEC3)
LAMPS = record(color=VEC3, intensity=SIZE, range=SIZE, shadow={"type": "boolean"},
               at={"type": "array", "maxItems": 32, "items": SEED})
DYNAMIC = record(ambient=VEC3, sun=SUN, fill=SUN, lamps=LAMPS,
                 water=record(height=SIZE, color=VEC3, intensity=SIZE, range=SIZE))
ATMOSPHERE = {  # underwater is needed by a level with water, so it is checked against the level
    "type": "object", "additionalProperties": False, "required": ["fog", "sky", "sampling"],
    "properties": {"fog": {"$ref": "fog"}, "underwater": {"$ref": "fog"},
                   "sky": record(top=VEC3, horizon=VEC3), "sampling": {"type": "string"}},
}
MOOD = record(authentic={"$ref": "rig_of_lights"}, atmosphere=ATMOSPHERE, dynamic=DYNAMIC)
KEY = record(seconds=SIZE, position=SEED, target=SEED)
KEY["properties"]["cut"] = {"const": True}  # optional: the key starts a new shot
TOUR = record(keys={"type": "array", "minItems": 2, "items": KEY})


@dataclass(frozen=True)
class Mesh:
    vertices: list[Point]
    triangles: list[tuple[int, int, int]]
    surfaces: list[int]

    def corners(self) -> list[tuple[Point, Point, Point]]:
        return [(self.vertices[a], self.vertices[b], self.vertices[c]) for a, b, c in self.triangles]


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


def place(level: dict[str, Any], seed: dict[str, Any]) -> Point:
    """The place that a seed names. The list `nav` holds the points of the nav graph of the source."""
    name, number = seed["list"], seed["number"]
    rows = level["nav"]["points"] if name == "nav" else [row["position"] for row in level[name]]
    if number >= len(rows):
        raise SourceError(f"the level has {len(rows)} {name} and no number {number}")
    x, y, z = (round(p + m, 3) for p, m in zip(rows[number], seed["move"], strict=True))
    return x, y, z


def _sun(sun: dict[str, Any], shadow: bool) -> dict[str, Any]:
    length = math.hypot(*sun["direction"])
    if not length:
        raise SourceError("a sun has no direction")
    return {"type": "directional", "color": sun["color"], "intensity": sun["intensity"], "shadow": shadow,
            "direction": [round(v / length, 5) for v in sun["direction"]]}


def _point(position: Point, light: dict[str, Any], floor: Solid, shadow: bool) -> dict[str, Any]:
    if not floor.blocks(position, (position[0], position[1] - DEEPEST, position[2])):
        raise SourceError(f"the lamp at {position} has no floor below it")
    return {"type": "point", "color": light["color"], "intensity": light["intensity"], "range": light["range"],
            "shadow": shadow, "position": list(position)}


def _water(level: dict[str, Any], mesh: Mesh, light: dict[str, Any]) -> list[Point]:
    """One place for each water height, over the wet triangle nearest to the middle of that water."""
    wet: dict[float, list[Point]] = {}
    for (a, b, c), surface in zip(mesh.corners(), mesh.surfaces, strict=True):
        if "water_y" in level["surfaces"][surface]:
            middle = (a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3, (a[2] + b[2] + c[2]) / 3
            wet.setdefault(level["surfaces"][surface]["water_y"], []).append(middle)
    out = []
    for height, middles in sorted(wet.items()):
        centre = [sum(p[k] for p in middles) / len(middles) for k in (0, 2)]
        x, _, z = min(middles, key=lambda p: math.dist((p[0], p[2]), centre))
        out.append((round(x, 3), round(height + light["height"], 3), round(z, 3)))
    return out


def propose(level: dict[str, Any], collision: bytes, mood: dict[str, Any]) -> tuple[dict[str, Any], dict[str, Any]]:
    """lights.json and atmosphere.json: a sun with shadows, a fill, the lamps and one light over each water."""
    check(mood, MOOD, "mood")
    mesh = read_collision(collision)
    dynamic, lamps, water = mood["dynamic"], mood["dynamic"]["lamps"], mood["dynamic"]["water"]
    floor = Solid(mesh.corners())
    lights = [_sun(dynamic["sun"], True), _sun(dynamic["fill"], False)]
    lights += [_point(place(level, seed), lamps, floor, lamps["shadow"]) for seed in lamps["at"]]
    over = _water(level, mesh, water)
    if over and "underwater" not in mood["atmosphere"]:
        raise SourceError("the level has water, and the mood has no underwater fog")
    lights += [_point(position, water, floor, False) for position in over]
    rigs = {"schema": "motech.lights/1", "authentic": mood["authentic"],
            "dynamic": {"ambient": dynamic["ambient"], "lights": lights}}
    return rigs, {"schema": "motech.atmosphere/1", **mood["atmosphere"]}


def _shot(solid: Solid, keys: list[tuple[float, Point, Point]]) -> None:
    """The camera flies through one shot, so every leg and view of it must be free."""
    if len(keys) < 2:
        raise SourceError(f"the shot at second {keys[0][0]} has one key and needs two")
    for (at, start, look), (_, end, after) in pairwise(keys):
        if solid.blocks(start, end):
            raise SourceError(f"the leg from second {at} crosses the level")
        for part in SAMPLES:
            eye, target = (tuple(x + (y - x) * part for x, y in zip(*line, strict=True))
                           for line in ((start, end), (look, after)))
            if solid.blocks((eye[0], eye[1], eye[2]), (target[0], target[1], target[2])):
                raise SourceError(f"the view is blocked {part} into the leg from second {at}")
    if solid.blocks(keys[-1][1], keys[-1][2]):
        raise SourceError(f"the view of the key at second {keys[-1][0]} is blocked")


def tour(level: dict[str, Any], collision: bytes, geometry: bytes, spec: dict[str, Any]) -> dict[str, Any]:
    """camera_tour.json: the camera flies straight from key to key. A key with `cut` starts a new shot at the seconds of
    the key before it, and the camera jumps there. `geometry` is the level.glb."""
    check(spec, TOUR, "tour")
    shots: list[list[tuple[float, Point, Point]]] = [[]]
    out: list[dict[str, Any]] = []
    for row in spec["keys"]:
        seconds, cut = row["seconds"], "cut" in row
        position, target = place(level, row["position"]), place(level, row["target"])
        if not out:
            if seconds or cut:
                raise SourceError("the tour must start at 0 seconds and without a cut")
        elif cut:
            if seconds != out[-1]["seconds"]:
                raise SourceError(f"the cut at second {seconds} must keep the second {out[-1]['seconds']}")
            shots.append([])
        elif seconds <= out[-1]["seconds"]:
            raise SourceError(f"the tour does not go forward at second {seconds}")
        shots[-1].append((seconds, position, target))
        out.append({"seconds": seconds, "position": list(position), "target": list(target), **({"cut": True} if cut else {})})
    solid = Solid([*read_collision(collision).corners(), *drawn(geometry)])
    for shot in shots:
        _shot(solid, shot)
    return {"schema": "motech.camera-tour/1", "loop": True, "keys": out}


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
