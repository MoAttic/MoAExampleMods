"""The `clip-patch` overlay: the timing, the weapon hold and authored clips, on the clips.bin of a figure.

`timing` comes first and gives a converted clip a new length. The frames of a source are written one for one at RATE,
which plays too fast when the source meant fewer a second. `trim` names the first and the last source frame that stay.
`speed` is how many of those pass in one frame of the clip, so 0.5 lasts twice as long. The frames between come from a
smooth curve through the source poses, which a clip that loops also follows from its last pose to its first. `close`
adds that many frames that ease from the last pose back to the first, for a clip whose ends lie apart. All that follows
counts frames of the timed clip.

`hold` sets both arms of every converted clip to carry a weapon, except in the clips that `keep` names. See core.hold.

The game takes the rest pose of a figure from frame 0 of idle_breath, and binds its model to it. So the
model and the rig joints move into the held pose too, and every tag of the rig takes the axes of the model there. The game
turns the head by the facing of its tag, so a tag that kept the axes of the source pose would turn it off the line of fire.

Each `adjust` adds its keys to a clip the figure has, before the hold.

Then each authored clip repeats the frames of the clip `over`, backwards when `backward` is set, and adds its keys. With
`still` set it repeats only the first of them, so a clip that plays once ends where it began. It
is made over the held clip, so it carries the weapon too. An overlay holds only keys that a person wrote. A key is
[frame, x, y, z]: degrees about the axes of the model, where y is up, the figure faces +z and +x is its left. The turns
apply about x, then y, then z, and are linear between keys. They bend a joint and all that hangs on it, so one overlay
fits rigs whose own joint axes differ. `plant` names joints that keep their lowest height, so a bent leg sinks the body
instead of lifting the feet.

At last every clip that steps over the ground starts at the same part of its stride, see `in_stride`. The game plays them
in one stride, so a fighter that turns from a run to a side step does not change its feet.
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
from core.hold import held, palms, seat
from core.n64gfx import Vec
from core.pack import Pack
from core.schema import check
from core.skin import (
    CLIPS,
    LOOPS,
    RATE,
    World,
    add,
    inverse,
    inverse_binds,
    minus,
    multiply,
    rotate,
    world,
)

MUZZLE = 0.35  # metres ahead of the hand
STEPS = ("run", "run_back", "strafe_left", "strafe_right")
FEET = ("foot_l", "foot_r")

_KEYS = {"type": "array", "minItems": 1, "items": {
    "type": "array", "minItems": 4, "maxItems": 4, "items": {"type": "number"}}}
_CLIP = {
    "type": "object", "additionalProperties": False, "required": ["name", "over", "frames", "plant", "joints"],
    "properties": {"name": {"$ref": "clip"}, "over": {"$ref": "clip"}, "frames": {"type": "integer", "minimum": 1},
                   "backward": {"type": "boolean"}, "still": {"type": "boolean"},
                   "plant": {"type": "array", "items": {"$ref": "id"}},
                   "joints": {"type": "object", "additionalProperties": _KEYS}}}
_HOLD = {
    "type": "object", "additionalProperties": False,
    "required": ["keep", "grip", "foregrip", "bend", "fingers", "blade", "carried"],
    "properties": {"keep": {"type": "array", "items": {"$ref": "clip"}}, "blade": {"type": "number"},
                   "carried": {"enum": ["hand", "forearm"]},
                   "fingers": {"type": "array", "minItems": 2, "maxItems": 2, "items": {"$ref": "vec3"}},
                   **{name: {"$ref": "vec3"} for name in ("grip", "foregrip", "bend")}}}
_ADJUST = {
    "type": "object", "additionalProperties": False, "required": ["clip", "joints"],
    "properties": {"clip": {"$ref": "clip"}, "joints": {"type": "object", "additionalProperties": _KEYS}}}
_TIMING = {
    "type": "object", "additionalProperties": False, "required": ["clip", "trim", "speed", "close"],
    "properties": {"clip": {"$ref": "clip"}, "speed": {"type": "number", "minimum": 0.05, "maximum": 20},
                   "trim": {"type": "array", "minItems": 2, "maxItems": 2, "items": {"type": "integer", "minimum": 0}},
                   "close": {"type": "integer", "minimum": 0, "maximum": 240}}}
SCHEMA = {"type": "object", "additionalProperties": False, "required": ["timing", "hold", "clips", "adjust"],
          "properties": {"timing": {"type": "array", "items": _TIMING}, "hold": _HOLD,
                         "clips": {"type": "array", "minItems": 1, "items": _CLIP},
                         "adjust": {"type": "array", "items": _ADJUST}}}


def _blend(poses: list[list[Any]], weights: list[float]) -> list[Any]:
    """The weighted sum of whole poses. Each rotation goes the short way round from that of the first pose."""
    out = []
    for places in zip(*poses, strict=True):
        near = places[0][1]
        signed = [w if sum(a * b for a, b in zip(near, turned, strict=True)) >= 0 else -w
                  for w, (_, turned) in zip(weights, places, strict=True)]
        position = tuple(sum(w * at[k] for w, (at, _) in zip(weights, places, strict=True)) for k in range(3))
        rotation = [sum(w * turned[k] for w, (_, turned) in zip(signed, places, strict=True)) for k in range(4)]
        length = math.hypot(*rotation)
        out.append((position, tuple(v / length for v in rotation)))
    return out


def _between(poses: list[list[Any]], at: float, loop: bool) -> list[Any]:
    """The pose at a time in frames, on the Catmull-Rom curve through all poses."""
    index = math.floor(at)
    part = at - index
    if part < 1e-9:
        return list(poses[index])
    # The pose before, the one the time follows first, the next and the one after that.
    around = [index, index - 1, index + 1, index + 2]
    picked = [poses[i % len(poses) if loop else min(max(i, 0), len(poses) - 1)] for i in around]
    square, cube = part * part, part * part * part
    return _blend(picked, [1 - 2.5 * square + 1.5 * cube, (-part + 2 * square - cube) / 2,
                           (part + 4 * square - 3 * cube) / 2, (cube - square) / 2])


def timed(frames: list[list[Any]], spec: dict[str, Any], loop: bool) -> list[list[Any]]:
    """The frames of a clip after its trim, its speed and its close."""
    first, last = spec["trim"]
    if not first <= last < len(frames):
        raise SourceError(f"{spec['clip']}: a trim of {first} to {last} does not lie in its {len(frames)} frames")
    kept, close = frames[first : last + 1], spec["close"]
    round_trip = loop and not close  # the curve itself leads from the last pose to the first
    span = len(kept) if round_trip else len(kept) - 1
    steps = round(span / spec["speed"])
    if span and not steps:
        raise SourceError(f"{spec['clip']}: at speed {spec['speed']} no frame of it is left")
    count = steps if round_trip else steps + 1
    out = [_between(kept, i * span / steps if steps else 0.0, round_trip) for i in range(count)]
    # The first frame of a loop follows its last, so the way back stops one short of it.
    whole = close + 1 if loop else close
    for i in range(1, close + 1):
        part = i / whole
        ease = part * part * (3 - 2 * part)
        out.append(_blend([kept[-1], kept[0]], [1 - ease, ease]))
    return out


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
    if spec.get("still"):
        base = base[:1]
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


def in_stride(parents: list[int], names: list[str], frames: list[list[Any]]) -> list[list[Any]]:
    """A loop that starts where the left foot is highest over the right one, read from the first harmonic of the two
    heights, so no single frame decides. A figure without two feet has no stride."""
    if not set(FEET) <= set(names):
        return frames
    left, right = (names.index(foot) for foot in FEET)
    apart = [places[left][0][1] - places[right][0][1] for places in (world(parents, pose) for pose in frames)]
    turns = [2 * math.pi * i / len(frames) for i in range(len(frames))]
    ahead = math.atan2(sum(a * math.sin(t) for a, t in zip(apart, turns, strict=True)),
                       sum(a * math.cos(t) for a, t in zip(apart, turns, strict=True)))
    first = round(ahead / (2 * math.pi) * len(frames)) % len(frames)
    return frames[first:] + frames[:first]


def _frames(body: bytes, row: dict[str, Any], joints: int) -> list[list[Any]]:
    out = []
    for f in range(row["frames"]):
        at = row["offset"] + 28 * joints * f
        values = [struct.unpack_from("<7f", body, at + 28 * j) for j in range(joints)]
        out.append([(v[:3], v[3:]) for v in values])
    return out


def _packed(frames: list[list[Any]]) -> bytes:
    return b"".join(struct.pack("<7f", *position, *rotation) for pose in frames for position, rotation in pose)


def _aim_tags(rig: dict[str, Any], names: list[str], bind: World, palm: Vec) -> None:
    """Gives every tag the axes of the model in the pose `bind`, and puts the weapon tags in the right palm, so a weapon
    placed by them points forward."""
    for tag in rig["tags"]:
        back = inverse(bind[names.index(tag["joint"])][1])
        tag["rotation"] = list(back)
        if tag["tag"] in ("tag_weapon", "tag_muzzle"):
            ahead = rotate(back, (0.0, 0.0, MUZZLE))
            tag["position"] = list(add(palm, ahead) if tag["tag"] == "tag_muzzle" else palm)


def _moved_model(data: bytes, old: World, new: World, pose: list[Any]) -> bytes:
    """The model bound to `new` in place of `old`."""
    document, blob = glb_parts(data)
    views, accessors = document["bufferViews"], document["accessors"]
    turns = [multiply(after[1], inverse(before[1])) for before, after in zip(old, new, strict=True)]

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
            store(at_positions, positions)
            store(at_normals, normals)
            accessors[attributes["POSITION"]] |= {"min": [min(positions[k::3]) for k in range(3)],
                                                  "max": [max(positions[k::3]) for k in range(3)]}
    at_binds, _ = numbers(document["skins"][0]["inverseBindMatrices"])
    store(at_binds, array("f", inverse_binds(new)))
    for node, (position, rotation) in zip(document["nodes"], pose, strict=False):  # the mesh node follows the joints
        node["translation"], node["rotation"] = list(position), list(rotation)
    return glb_file(document, bytes(blob))


def apply(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    """Times the clips of the clips.bin that `to` names, holds the weapon in them, then appends the authored clips."""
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
    body = pack.files[tracks]
    rows = {row["name"]: row for row in listing["clips"]}
    clips = {name: _frames(body, row, len(names)) for name, row in rows.items()}
    hold = spec["hold"]
    if "idle_breath" not in rows or set(hold["keep"]) - set(rows):
        raise SourceError(f"{entry['file']}: the hold needs idle_breath and may keep only clips that the figure has")
    model = f"models/{base.removeprefix('data/')}.glb"
    if model not in pack.files:
        raise SourceError(f"{entry['file']}: the hold reads the palms from {model}, which the pack lacks")
    grasp = palms(pack.files[model], parents, names, rest, hold["carried"])
    retimed = [change["clip"] for change in spec["timing"]]
    if len(set(retimed)) != len(retimed) or set(retimed) - set(rows):
        raise SourceError(f"{entry['file']}: timing names each clip that the figure has at most once, not {retimed}")
    for change in spec["timing"]:
        clips[change["clip"]] = timed(clips[change["clip"]], change, rows[change["clip"]]["loop"])
    # Added motion goes into the source frames before the hold, so the hold keeps the weapon level through it. They are
    # read here and written last, so an authored clip that repeats the frames of one does not carry the motion.
    if unknown := {change["clip"] for change in spec["adjust"]} - set(rows):
        raise SourceError(f"{entry['file']}: the figure lacks the clips {sorted(unknown)} to adjust")
    moved = {change["clip"]: patched(parents, names, clips[change["clip"]],
                                     {"name": change["clip"], "frames": len(clips[change["clip"]]), "plant": [],
                                      "joints": change["joints"]})
             for change in spec["adjust"]}

    def armed(name: str, frames: list[list[Any]]) -> list[list[Any]]:
        if name not in hold["keep"]:
            frames = [held(parents, names, rest, pose, grasp, hold) for pose in frames]
        # Rounded as the file stores them, so the bind and the authored clips start from the pose the game reads.
        return _frames(_packed(frames), {"frames": len(frames), "offset": 0}, len(names))

    clips = {name: armed(name, frames) for name, frames in clips.items()}
    idle = clips["idle_breath"][0]
    bind = world(parents, idle)
    _aim_tags(rig, names, bind, seat(parents, names, idle, grasp, hold))
    bound = _moved_model(pack.files[model], world(parents, rest), bind, idle)
    for joint, (position, rotation) in zip(rig["joints"], idle, strict=True):
        joint["position"], joint["rotation"] = list(position), list(rotation)
    for clip in spec["clips"]:
        name = clip["name"]
        if name in rows or name not in CLIPS or clip["over"] not in rows:
            raise SourceError(f"{entry['file']}: {name} is a clip the figure has, or {clip['over']} is one it lacks")
        rows[name] = {"name": name, "source_clip": rows[clip["over"]]["source_clip"], "rate": RATE, "loop": name in LOOPS}
        clips[name] = patched(parents, names, clips[clip["over"]], clip)
    clips |= {name: armed(name, frames) for name, frames in moved.items()}
    clips |= {name: in_stride(parents, names, clips[name]) for name in STEPS if name in clips}
    written = bytearray(body[:12] + struct.pack("<I", len(clips)))
    listing["clips"] = []
    for name, frames in clips.items():
        listing["clips"].append(rows[name] | {"frames": len(frames), "offset": len(written)})
        written += _packed(frames)
    source = {"overlay": f"overlays/{pack.id}/{entry['file']}"}
    for path, content in ((tracks, bytes(written)), (f"{base}/clips.json", json_bytes(listing)),
                          (f"{base}/rig.json", json_bytes(rig)), (model, bound)):
        pack.files[path] = content
        pack.sources[path] = [*pack.sources[path], source]
    refresh_moves(pack, base.rsplit("/", 1)[1])
