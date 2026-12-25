"""The `clip-patch` overlay: authored clips made over a converted one, on the clips.bin of a figure.

An overlay holds only keys that a person wrote. Each new clip repeats the frames of the clip `over` and adds its keys.
A key is [frame, x, y, z]: degrees about the axes of the model, where y is up, the figure faces +z and +x is its left.
The turns apply about x, then y, then z, and are linear between keys. They bend a joint and all that hangs on it, so one
overlay fits rigs whose own joint axes differ. `plant` names joints that keep their lowest height, so a crouch sinks the
body instead of lifting the feet.
"""

import json
import math
import struct
from itertools import pairwise
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.pack import Pack
from core.schema import check
from core.skin import CLIPS, LOOPS, RATE, World, inverse, multiply, world

_KEYS = {"type": "array", "minItems": 1, "items": {
    "type": "array", "minItems": 4, "maxItems": 4, "items": {"type": "number"}}}
_CLIP = {
    "type": "object", "additionalProperties": False, "required": ["name", "over", "frames", "plant", "joints"],
    "properties": {"name": {"$ref": "clip"}, "over": {"$ref": "clip"}, "frames": {"type": "integer", "minimum": 1},
                   "plant": {"type": "array", "items": {"$ref": "id"}},
                   "joints": {"type": "object", "additionalProperties": _KEYS}}}
SCHEMA = {"type": "object", "additionalProperties": False, "required": ["clips"],
          "properties": {"clips": {"type": "array", "minItems": 1, "items": _CLIP}}}


def angles(keys: list[list[float]], frame: int) -> list[float]:
    if frame <= keys[0][0]:
        return keys[0][1:]
    for (a, *low), (b, *high) in pairwise(keys):
        if frame <= b:
            part = (frame - a) / (b - a)
            return [x + (y - x) * part for x, y in zip(low, high, strict=True)]
    return keys[-1][1:]


def turn(degrees: list[float]) -> tuple[float, float, float, float]:
    out = (0.0, 0.0, 0.0, 1.0)
    for axis, angle in enumerate(degrees):
        half = math.radians(angle) / 2
        step = [0.0, 0.0, 0.0, math.cos(half)]
        step[axis] = math.sin(half)
        out = multiply((step[0], step[1], step[2], step[3]), out)
    return out


def patched(parents: list[int], names: list[str], base: list[list[Any]], spec: dict[str, Any]) -> list[list[Any]]:
    """The frames of one authored clip. `base` holds frames of (position, rotation) in the space of the parent."""
    number = {name: i for i, name in enumerate(names)}
    if unknown := (set(spec["joints"]) | set(spec["plant"])) - set(number):
        raise SourceError(f"{spec['name']}: the figure has no joints {sorted(unknown)}")
    for keys in spec["joints"].values():
        if any(b[0] <= a[0] for a, b in pairwise(keys)) or keys[-1][0] >= spec["frames"]:
            raise SourceError(f"{spec['name']}: keys must go forward and stay inside the clip")
    out = []
    for frame in range(spec["frames"]):
        pose = list(base[frame % len(base)])
        before: World = world(parents, pose)
        for name, keys in spec["joints"].items():
            joint = number[name]
            now = world(parents, pose)
            above = now[parents[joint]][1] if parents[joint] >= 0 else (0.0, 0.0, 0.0, 1.0)
            turned = multiply(turn(angles(keys, frame)), now[joint][1])
            pose[joint] = (pose[joint][0], multiply(inverse(above), turned))
        if spec["plant"]:
            after = world(parents, pose)
            drop = min(before[number[n]][0][1] for n in spec["plant"]) - min(after[number[n]][0][1] for n in spec["plant"])
            for joint, parent in enumerate(parents):
                if parent < 0:
                    (x, y, z), rotation = pose[joint]
                    pose[joint] = ((x, y + drop, z), rotation)
        out.append(pose)
    return out


def apply(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    """Appends the clips of the overlay to the clips.bin that `to` names, and lists them in the clips.json beside it."""
    spec = json.loads(data)
    check(spec, SCHEMA, entry["file"])
    tracks = entry["to"]
    base = tracks.rsplit("/", 1)[0]
    if tracks not in pack.files or entry["base"]["path"] != tracks:
        raise SourceError(f"{entry['file']}: a clip patch names the clips.bin it was made for")
    rig = json.loads(pack.files[f"{base}/rig.json"])
    listing = json.loads(pack.files[f"{base}/clips.json"])
    names = [j["name"] for j in rig["joints"]]
    parents = [j["parent"] for j in rig["joints"]]
    body = bytearray(pack.files[tracks])
    rows = {row["name"]: row for row in listing["clips"]}
    for clip in spec["clips"]:
        name = clip["name"]
        if name in rows or name not in CLIPS or clip["over"] not in rows:
            raise SourceError(f"{entry['file']}: {name} is a clip the figure has, or {clip['over']} is one it lacks")
        over = rows[clip["over"]]
        frames = []
        for f in range(over["frames"]):
            at = over["offset"] + 28 * len(names) * f
            values = [struct.unpack_from("<7f", body, at + 28 * j) for j in range(len(names))]
            frames.append([(v[:3], v[3:]) for v in values])
        row = {"name": name, "source_clip": over["source_clip"], "frames": clip["frames"], "rate": RATE,
               "loop": name in LOOPS, "offset": len(body)}
        for pose in patched(parents, names, frames, clip):
            for position, rotation in pose:
                body += struct.pack("<7f", *position, *rotation)
        rows[name] = row
        listing["clips"].append(row)
    struct.pack_into("<I", body, 12, len(listing["clips"]))
    source = {"overlay": f"overlays/{pack.id}/{entry['file']}"}
    for path, content in ((tracks, bytes(body)), (f"{base}/clips.json", json_bytes(listing))):
        pack.files[path] = content
        pack.sources[path] = [*pack.sources[path], source]
