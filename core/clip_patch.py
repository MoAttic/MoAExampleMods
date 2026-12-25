"""The `clip-patch` overlay: the weapon hold and authored clips, on the clips.bin of a figure.

`hold` sets both arms of every converted clip to carry a weapon, except in the clips that `keep` names, and turns the
weapon tags of the rig to match. See core.hold.

The game takes the rest pose of a figure from frame 0 of idle_breath, and binds its model and ragdoll to it. So the
model, the rig joints and the ragdoll lengths move into the held pose too.

Each `adjust` adds its keys to a clip the figure has, before the hold.

Then each authored clip repeats the frames of the clip `over`, backwards when `backward` is set, and adds its keys. It
is made over the held clip, so it carries the weapon too. An overlay holds only keys that a person wrote. A key is
[frame, x, y, z]: degrees about the axes of the model, where y is up, the figure faces +z and +x is its left. The turns
apply about x, then y, then z, and are linear between keys. They bend a joint and all that hangs on it, so one overlay
fits rigs whose own joint axes differ. `plant` names joints that keep their lowest height, so a bent leg sinks the body
instead of lifting the feet.
"""

import json
import math
import struct
from array import array
from itertools import pairwise
from typing import Any

from core import SourceError
from core.catalog import refresh_moves
from core.files import glb_file, glb_parts, json_bytes
from core.hold import facings, held, palms, seat
from core.n64gfx import Quat, Vec
from core.pack import Pack
from core.schema import check
from core.skin import (
    CLIPS,
    LOOPS,
    RATE,
    World,
    add,
    box_centre,
    inverse,
    inverse_binds,
    minus,
    multiply,
    rotate,
    world,
)

MUZZLE = 0.35  # metres ahead of the hand

_KEYS = {"type": "array", "minItems": 1, "items": {
    "type": "array", "minItems": 4, "maxItems": 4, "items": {"type": "number"}}}
_CLIP = {
    "type": "object", "additionalProperties": False, "required": ["name", "over", "frames", "plant", "joints"],
    "properties": {"name": {"$ref": "clip"}, "over": {"$ref": "clip"}, "frames": {"type": "integer", "minimum": 1},
                   "backward": {"type": "boolean"}, "plant": {"type": "array", "items": {"$ref": "id"}},
                   "joints": {"type": "object", "additionalProperties": _KEYS}}}
_HOLD = {
    "type": "object", "additionalProperties": False,
    "required": ["keep", "square", "grip", "foregrip", "bend", "fingers", "blade", "carried"],
    "properties": {"keep": {"type": "array", "items": {"$ref": "clip"}},
                   "square": {"type": "array", "items": {"$ref": "clip"}}, "blade": {"type": "number"},
                   "carried": {"enum": ["hand", "forearm"]},
                   "fingers": {"type": "array", "minItems": 2, "maxItems": 2, "items": {"$ref": "vec3"}},
                   **{name: {"$ref": "vec3"} for name in ("grip", "foregrip", "bend")}}}
_ADJUST = {
    "type": "object", "additionalProperties": False, "required": ["clip", "joints"],
    "properties": {"clip": {"$ref": "clip"}, "joints": {"type": "object", "additionalProperties": _KEYS}}}
SCHEMA = {"type": "object", "additionalProperties": False, "required": ["hold", "clips", "adjust"],
          "properties": {"hold": _HOLD, "clips": {"type": "array", "minItems": 1, "items": _CLIP},
                         "adjust": {"type": "array", "items": _ADJUST}}}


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
    if spec.get("backward"):
        base = base[::-1]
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


def _frames(body: bytearray, row: dict[str, Any], joints: int) -> list[list[Any]]:
    out = []
    for f in range(row["frames"]):
        at = row["offset"] + 28 * joints * f
        values = [struct.unpack_from("<7f", body, at + 28 * j) for j in range(joints)]
        out.append([(v[:3], v[3:]) for v in values])
    return out


def _packed(frames: list[list[Any]]) -> bytes:
    return b"".join(struct.pack("<7f", *position, *rotation) for pose in frames for position, rotation in pose)


def _aim_tags(rig: dict[str, Any], palm: Vec, facing: Quat) -> None:
    """Puts the weapon tags in the right palm with the axes of the model at the facing the hold gives that hand, so a
    weapon placed by them points forward."""
    back = inverse(facing)
    ahead = rotate(back, (0.0, 0.0, MUZZLE))
    for tag in rig["tags"]:
        if tag["tag"] in ("tag_weapon", "tag_muzzle"):
            tag["rotation"] = list(back)
            tag["position"] = list(add(palm, ahead) if tag["tag"] == "tag_muzzle" else palm)


def _moved_model(data: bytes, old: World, new: World, pose: list[Any]) -> tuple[bytes, list[list[Vec]]]:
    """The model bound to `new` in place of `old`, and its vertices by the joint they follow."""
    document, blob = glb_parts(data)
    views, accessors = document["bufferViews"], document["accessors"]
    turns = [multiply(after[1], inverse(before[1])) for before, after in zip(old, new, strict=True)]
    clouds: list[list[Vec]] = [[] for _ in new]

    def numbers(index: int) -> tuple[int, "array[Any]"]:
        accessor = accessors[index]
        view = views[accessor["bufferView"]]
        values = array({5126: "f", 5123: "H"}[accessor["componentType"]])
        values.frombytes(bytes(blob[view["byteOffset"] : view["byteOffset"] + view["byteLength"]]))
        return view["byteOffset"], values

    def store(at: int, values: "array[Any]") -> None:
        raw = values.tobytes()
        blob[at : at + len(raw)] = raw

    for mesh in document["meshes"]:
        for primitive in mesh["primitives"]:
            attributes = primitive["attributes"]
            _, joints = numbers(attributes["JOINTS_0"])
            at_positions, positions = numbers(attributes["POSITION"])
            at_normals, normals = numbers(attributes["NORMAL"])
            for vertex in range(len(positions) // 3):
                joint, span = joints[4 * vertex], slice(3 * vertex, 3 * vertex + 3)
                point = add(new[joint][0], rotate(turns[joint], minus(tuple(positions[span]), old[joint][0])))
                positions[span] = array("f", point)
                normals[span] = array("f", rotate(turns[joint], tuple(normals[span])))
                clouds[joint].append((positions[span][0], positions[span][1], positions[span][2]))
            store(at_positions, positions)
            store(at_normals, normals)
            accessors[attributes["POSITION"]] |= {"min": [min(positions[k::3]) for k in range(3)],
                                                  "max": [max(positions[k::3]) for k in range(3)]}
    at_binds, _ = numbers(document["skins"][0]["inverseBindMatrices"])
    store(at_binds, array("f", inverse_binds(new)))
    for node, (position, rotation) in zip(document["nodes"], pose, strict=False):  # the mesh node follows the joints
        node["translation"], node["rotation"] = list(position), list(rotation)
    return glb_file(document, bytes(blob)), clouds


def _lengths(ragdoll: dict[str, Any], names: list[str], bind: World, clouds: list[list[Vec]]) -> None:
    """The capsule of each body, by the rule the game checks it with."""
    bodies = ragdoll["joints"]
    for i, body in enumerate(bodies):
        joint = names.index(body["bone"])
        start = bind[joint][0]
        below = next((names.index(other["bone"]) for other in bodies if other["parent"] == i), None)
        end = bind[below][0] if below is not None else box_centre(clouds[joint] or [start])
        body["half_length"] = max(math.dist(start, end) / 2 - body["radius"], 0.0)


def apply(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    """Holds the weapon in the clips of the clips.bin that `to` names, then appends the authored clips."""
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
    rest = [(j["position"], j["rotation"]) for j in rig["joints"]]
    ragdoll = json.loads(pack.files[f"{base}/ragdoll.json"])
    body = bytearray(pack.files[tracks])
    rows = {row["name"]: row for row in listing["clips"]}
    hold = spec["hold"]
    if "idle_breath" not in rows or set(hold["keep"]) - set(rows):
        raise SourceError(f"{entry['file']}: the hold needs idle_breath and may keep only clips that the figure has")
    model = f"models/{base.removeprefix('data/')}.glb"
    if model not in pack.files:
        raise SourceError(f"{entry['file']}: the hold reads the palms from {model}, which the pack lacks")
    grasp = palms(pack.files[model], parents, names, rest, hold["carried"])
    # Added motion goes into the source frames before the hold, so the hold keeps the weapon level through it. They are
    # read here and written last, so an authored clip that repeats the frames of one does not carry the motion.
    if unknown := {change["clip"] for change in spec["adjust"]} - set(rows):
        raise SourceError(f"{entry['file']}: the figure lacks the clips {sorted(unknown)} to adjust")
    moved = {change["clip"]: patched(parents, names, _frames(body, rows[change["clip"]], len(names)),
                                     {"name": change["clip"], "frames": rows[change["clip"]]["frames"], "plant": [],
                                      "joints": change["joints"]})
             for change in spec["adjust"]}
    for name, row in rows.items():
        if name not in hold["keep"]:
            square = name in hold["square"]
            frames = [held(parents, names, rest, pose, grasp, hold, square) for pose in _frames(body, row, len(names))]
            body[row["offset"] : row["offset"] + 28 * len(names) * row["frames"]] = _packed(frames)
    idle = _frames(body, rows["idle_breath"], len(names))[0]
    _aim_tags(rig, seat(parents, names, idle, grasp, hold), facings(parents, names, rest, grasp, hold)[0])
    bind = world(parents, idle)
    bound, clouds = _moved_model(pack.files[model], world(parents, rest), bind, idle)
    _lengths(ragdoll, names, bind, clouds)
    for joint, (position, rotation) in zip(rig["joints"], idle, strict=True):
        joint["position"], joint["rotation"] = list(position), list(rotation)
    for clip in spec["clips"]:
        name = clip["name"]
        if name in rows or name not in CLIPS or clip["over"] not in rows:
            raise SourceError(f"{entry['file']}: {name} is a clip the figure has, or {clip['over']} is one it lacks")
        over = rows[clip["over"]]
        row = {"name": name, "source_clip": over["source_clip"], "frames": clip["frames"], "rate": RATE,
               "loop": name in LOOPS, "offset": len(body)}
        body += _packed(patched(parents, names, _frames(body, over, len(names)), clip))
        rows[name] = row
        listing["clips"].append(row)
    for name, frames in moved.items():
        if name not in hold["keep"]:
            frames = [held(parents, names, rest, pose, grasp, hold, name in hold["square"]) for pose in frames]
        row = rows[name]
        body[row["offset"] : row["offset"] + 28 * len(names) * row["frames"]] = _packed(frames)
    struct.pack_into("<I", body, 12, len(listing["clips"]))
    source = {"overlay": f"overlays/{pack.id}/{entry['file']}"}
    for path, content in ((tracks, bytes(body)), (f"{base}/clips.json", json_bytes(listing)),
                          (f"{base}/rig.json", json_bytes(rig)), (f"{base}/ragdoll.json", json_bytes(ragdoll)),
                          (model, bound)):
        pack.files[path] = content
        pack.sources[path] = [*pack.sources[path], source]
    refresh_moves(pack, base.rsplit("/", 1)[1])
