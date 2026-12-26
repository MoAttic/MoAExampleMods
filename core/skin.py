"""Writes the pack files of one skinned figure: model, rig, clips, ragdoll, textures and icon.

A reader gives the figure in the units of its source, z up and facing -y. The files are in metres, y up and facing +z,
so every vector turns by (x, y, z) to (x, z, -y). Each vertex follows one joint.

clips.bin holds `MTCL`, version, joint count and clip count as four 32 bit little endian words. Then comes each clip: for
each frame, for each joint, seven 32 bit floats: position x, y, z and rotation x, y, z, w in the space of the parent.
clips.json gives the byte offset of each clip.
"""

import math
import struct
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.catalog import Fighter
from core.files import INDICES, Glb, json_bytes, png
from core.n64gfx import Batch, Corner, Place, Quat, Vec, unit
from core.pack import Pack

CLIPS = (
    "portrait", "idle_breath", "run", "run_back", "strafe_left", "strafe_right", "jump", "climb", "swim_idle",
    "swim_forward", "shoot", "pain", "death",
)
LOOPS = frozenset(
    {"idle_breath", "run", "run_back", "strafe_left", "strafe_right", "climb", "swim_idle", "swim_forward"})
RATE = 30
ICON = 128
World = list[tuple[Vec, Quat]]


@dataclass(frozen=True)
class Body:
    """One bone of the ragdoll. The bone it hangs on is the nearest joint above it that is a bone too."""

    joint: str
    mass: float
    hinge: bool = False
    swing: float = 0.8
    twist: float = 0.4
    strength: float = 0.5


@dataclass
class Figure:
    id: str
    title: str
    metres: float  # for one unit of the source
    joints: list[str]
    parents: list[int]  # -1 for a root, else a lower number
    batches: list[Batch]
    textures: dict[int, tuple[int, int, list[bytes]]]
    clips: dict[str, tuple[int, list[list[Place]]]]  # name to source clip and frames of one place for each joint
    hand: str  # the joint that holds the weapon
    head: str
    chest: str
    upper: list[str]
    lower: list[str]
    bodies: list[Body]
    rest: list[Place] | None = None  # the bind pose of the source; None takes the first frame of the idle clip
    pixel_uvs: bool = True  # whether the source counts texture places in texels and not in fractions of the picture
    # A joint whose pivot lies away from its limb, and the joint of the other side that shows where it belongs.
    stray: tuple[str, str] | None = None
    # The side whose upper arm ring stays on the torso, see keep_shoulder.
    shoulder: str | None = None


def rotate(q: Quat, v: Vec) -> Vec:
    x, y, z, w = q
    tx, ty, tz = 2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])
    return (v[0] + w * tx + y * tz - z * ty, v[1] + w * ty + z * tx - x * tz, v[2] + w * tz + x * ty - y * tx)


def multiply(a: Quat, b: Quat) -> Quat:
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def inverse(q: Quat) -> Quat:
    return -q[0], -q[1], -q[2], q[3]


def add(a: Vec, b: Vec) -> Vec:
    return a[0] + b[0], a[1] + b[1], a[2] + b[2]


def minus(a: Vec, b: Vec) -> Vec:
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def turned(v: tuple[float, ...], scale: float) -> Vec:
    return v[0] * scale, v[2] * scale, -v[1] * scale


def converted(place: Place, metres: float) -> Place:
    at, (x, y, z, w) = place
    return turned(at, metres), (x, z, -y, w)


def world(parents: list[int], pose: list[Place]) -> World:
    out: World = []
    for parent, (at, turn) in zip(parents, pose, strict=True):
        if parent >= len(out):
            raise SourceError("a joint comes before its parent")
        if parent >= 0:
            base, up = out[parent]
            at, turn = add(base, rotate(up, at)), unit(multiply(up, turn))
        out.append((at, turn))
    return out


@dataclass
class Part:
    """One batch in the bind pose: world positions and normals."""

    batch: Batch
    positions: list[Vec]
    normals: list[Vec]
    uvs: list[tuple[float, float]]


def posed(figure: Figure, bind: World) -> list[Part]:
    out = []
    for batch in figure.batches:
        positions, normals, uvs = [], [], []
        sized = batch.texture is not None and figure.pixel_uvs
        width, height = figure.textures[batch.texture][:2] if sized and batch.texture is not None else (1, 1)
        for corner in batch.corners:
            at, turn = bind[corner.joint]
            positions.append(add(at, rotate(turn, turned(corner.position, figure.metres))))
            normal = turned(corner.normal, 1)
            length = math.hypot(*normal)
            if not length:
                raise SourceError("a vertex has no normal")
            normals.append(rotate(turn, (normal[0] / length, normal[1] / length, normal[2] / length)))
            uvs.append((corner.uv[0] / width, corner.uv[1] / height))
        out.append(Part(batch, positions, normals, uvs))
    return out


def _flat(rows: Any) -> list[float]:
    return [v for row in rows for v in row]


def inverse_binds(bind: World) -> list[float]:
    """The column major matrices that take a vertex of the model into the space of each joint."""
    matrices: list[float] = []
    for at, turn in bind:
        back = inverse(turn)
        for axis in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)):
            matrices += [*rotate(back, axis), 0.0]
        matrices += [*rotate(back, (-at[0], -at[1], -at[2])), 1.0]
    return matrices


def model(figure: Figure, parts: list[Part], bind: World, rest: list[Place], images: dict[int, str]) -> bytes:
    """The skinned model. `images` gives the pack path of each texture."""
    glb = Glb()
    materials: list[dict[str, Any]] = []
    primitives: list[dict[str, Any]] = []
    keys: dict[tuple[object, ...], int] = {}
    uris = sorted({p.batch.texture for p in parts if p.batch.texture is not None})
    samplers: list[dict[str, int]] = []
    textures: list[dict[str, int]] = []
    for part in parts:
        batch = part.batch
        key = (batch.texture, batch.colour, batch.mirror)
        if key not in keys:
            shade: dict[str, Any] = {"metallicFactor": 0, "roughnessFactor": 1}
            material: dict[str, Any] = {"pbrMetallicRoughness": shade, "doubleSided": True}
            material["extras"] = {"prim": list(batch.colour), "env": [0, 0, 0, 255]}
            if batch.texture is not None:
                sampler = {"wrapS": 33648 if batch.mirror else 10497, "wrapT": 10497, "magFilter": 9729}
                if sampler not in samplers:
                    samplers.append(sampler)
                entry = {"source": uris.index(batch.texture), "sampler": samplers.index(sampler)}
                if entry not in textures:
                    textures.append(entry)
                shade["baseColorTexture"] = {"index": textures.index(entry)}
                material["extras"] |= {"variations": [images[batch.texture]], "frame_ticks": 0}
                if any(0 in frame[3::4] for frame in figure.textures[batch.texture][2]):
                    material |= {"alphaMode": "MASK", "alphaCutoff": 0.5}
            keys[key] = len(materials)
            materials.append(material)
        joints = [c.joint for c in batch.corners]
        attributes = {
            "POSITION": glb.add(_flat(part.positions), "VEC3"),
            "NORMAL": glb.add(_flat(part.normals), "VEC3"),
            "TEXCOORD_0": glb.add(_flat(part.uvs), "VEC2"),
            "JOINTS_0": glb.add(_flat((j, 0, 0, 0) for j in joints), "VEC4", "u16"),
            "WEIGHTS_0": glb.add(_flat((1.0, 0.0, 0.0, 0.0) for _ in joints), "VEC4"),
        }
        indices = glb.add(_flat(batch.faces), "SCALAR", "u16", INDICES)
        extras = {"bone": joints[0]}
        primitives.append({"attributes": attributes, "indices": indices, "material": keys[key], "extras": extras})
    matrices = inverse_binds(bind)
    nodes: list[dict[str, Any]] = []
    for i, (name, (at, turn)) in enumerate(zip(figure.joints, rest, strict=True)):
        node: dict[str, Any] = {"name": name, "translation": list(at), "rotation": list(turn)}
        if children := [k for k, parent in enumerate(figure.parents) if parent == i]:
            node["children"] = children
        nodes.append(node)
    nodes.append({"name": figure.id, "mesh": 0, "skin": 0})
    roots = [i for i, parent in enumerate(figure.parents) if parent < 0]
    skin = {"joints": list(range(len(figure.joints))), "inverseBindMatrices": glb.add(matrices, "MAT4")}
    document: dict[str, Any] = {
        "scene": 0, "scenes": [{"nodes": [*roots, len(nodes) - 1]}], "nodes": nodes, "skins": [skin],
        "meshes": [{"name": figure.id, "primitives": primitives}], "materials": materials,
    }
    if uris:
        document |= {"images": [{"uri": images[n]} for n in uris], "textures": textures, "samplers": samplers}
    return glb.finish(**document)


def _cloud(figure: Figure, parts: list[Part], joint: int) -> list[Vec]:
    return [p for part in parts for p, c in zip(part.positions, part.batch.corners, strict=True) if c.joint == joint]


def box_centre(points: list[Vec]) -> Vec:
    low = [min(p[k] for p in points) for k in range(3)]
    high = [max(p[k] for p in points) for k in range(3)]
    return (low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2


def rig(figure: Figure, parts: list[Part], bind: World, rest: list[Place]) -> dict[str, Any]:
    """Joints and the five mounts. A mount has the axes of the model in the bind pose."""
    number = {name: i for i, name in enumerate(figure.joints)}

    def tag(name: str, joint: str, target: Vec) -> dict[str, Any]:
        at, turn = bind[number[joint]]
        back = inverse(turn)
        return {"tag": name, "joint": joint, "position": list(rotate(back, minus(target, at))), "rotation": list(back)}

    hand = bind[number[figure.hand]][0]
    chest = box_centre(_cloud(figure, parts, number[figure.chest]))
    head = box_centre(_cloud(figure, parts, number[figure.head]))
    joints = [
        {"name": name, "parent": parent, "position": list(at), "rotation": list(turn)}
        for name, parent, (at, turn) in zip(figure.joints, figure.parents, rest, strict=True)
    ]
    tags = [
        tag("tag_weapon", figure.hand, hand),
        tag("tag_muzzle", figure.hand, add(hand, (0.0, 0.0, 0.35))),
        tag("tag_head", figure.head, head),
        tag("tag_chest", figure.chest, chest),
        tag("tag_flag", figure.chest, add(chest, (0.0, 0.0, -0.2))),
    ]
    return {"schema": "motech.rig/1", "joints": joints, "tags": tags, "upper": figure.upper, "lower": figure.lower}


def ragdoll(figure: Figure, parts: list[Part], bind: World) -> dict[str, Any]:
    """A capsule for each body: from its joint to the next body below it, as thick as its own vertices. A body with no
    vertex of its own and no body below it has no length, which the game refuses, so it is left out."""
    number = {name: i for i, name in enumerate(figure.joints)}
    listed = [number[body.joint] for body in figure.bodies]
    bodies = [body for body, joint in zip(figure.bodies, listed, strict=True)
              if _cloud(figure, parts, joint)
              or any(k != joint and figure.parents[k] >= 0 and _hangs(figure.parents, k, joint, listed) for k in listed)]
    order = [number[body.joint] for body in bodies]
    joints = []
    for body, joint in zip(bodies, order, strict=True):
        above = figure.parents[joint]
        while above >= 0 and above not in order:
            above = figure.parents[above]
        points = _cloud(figure, parts, joint) or [bind[joint][0]]
        below = [bind[k][0] for k in order if figure.parents[k] >= 0 and _hangs(figure.parents, k, joint, order)]
        start = bind[joint][0]
        end = below[0] if below else box_centre(points)
        axis = minus(end, start)
        length = math.hypot(*axis)
        sides = []
        for p in points:
            off = minus(p, start)
            along = sum(a * b for a, b in zip(off, axis, strict=True)) / length**2 if length else 0.0
            sides.append(math.dist(off, (axis[0] * along, axis[1] * along, axis[2] * along)))
        radius = max(sorted(sides)[len(sides) // 2], 0.03)
        joints.append({
            "bone": body.joint, "parent": order.index(above) if above >= 0 else -1,
            "kind": "hinge" if body.hinge else "ball", "radius": radius,
            "half_length": max(length / 2 - radius, 0.0), "mass": body.mass, "swing": body.swing,
            "twist_min": -body.twist, "twist_max": body.twist, "strength": body.strength,
        })
    return {"schema": "motech.ragdoll/1", "joints": joints}


def _hangs(parents: list[int], child: int, joint: int, order: list[int]) -> bool:
    """Whether `joint` is the nearest body above `child`."""
    at = parents[child]
    while at >= 0 and at not in order:
        at = parents[at]
    return at == joint


def clips(figure: Figure, tracks: str) -> tuple[bytes, dict[str, Any]]:
    if unknown := set(figure.clips) - set(CLIPS):
        raise SourceError(f"{sorted(unknown)} are no clip names")
    data = bytearray(struct.pack("<4sIII", b"MTCL", 1, len(figure.joints), len(figure.clips)))
    rows = []
    for name in (n for n in CLIPS if n in figure.clips):
        source, frames = figure.clips[name]
        rows.append({"name": name, "source_clip": source, "frames": len(frames), "rate": RATE, "loop": name in LOOPS,
                     "offset": len(data)})
        for pose in frames:
            if len(pose) != len(figure.joints):
                raise SourceError(f"a frame of {name} does not place every joint")
            for place in pose:
                at, turn = converted(place, figure.metres)
                data += struct.pack("<7f", *at, *turn)
    return bytes(data), {"schema": "motech.clips/1", "tracks": tracks, "joints": len(figure.joints), "clips": rows}


def picture(figure: Figure, parts: list[Part], focus: list[Vec], size: int = ICON) -> bytes:
    """RGBA pixels of the parts seen from the front, framed on `focus`, lit by their normals."""
    low = [min(p[k] for p in focus) for k in range(3)]
    high = [max(p[k] for p in focus) for k in range(3)]
    extent = max(high[0] - low[0], high[1] - low[1])
    if not extent:
        raise SourceError("the points to frame have no size")
    scale = size * 0.9 / extent
    middle = (low[0] + high[0]) / 2, (low[1] + high[1]) / 2
    color, depth = bytearray(4 * size * size), [-math.inf] * (size * size)
    light = (0.4, 0.5, 0.77)
    for part in parts:
        image = figure.textures[part.batch.texture] if part.batch.texture is not None else None
        for face in part.batch.faces:
            xs = [(part.positions[i][0] - middle[0]) * scale + size / 2 for i in face]
            ys = [size / 2 - (part.positions[i][1] - middle[1]) * scale for i in face]
            area = (xs[1] - xs[0]) * (ys[2] - ys[0]) - (xs[2] - xs[0]) * (ys[1] - ys[0])
            if abs(area) < 1e-9:
                continue
            shades = [0.45 + 0.65 * max(sum(a * b for a, b in zip(part.normals[i], light, strict=True)), 0) for i in face]
            for y in range(max(0, int(min(ys))), min(size, int(max(ys)) + 1)):
                for x in range(max(0, int(min(xs))), min(size, int(max(xs)) + 1)):
                    b = ((x + 0.5 - xs[0]) * (ys[2] - ys[0]) - (xs[2] - xs[0]) * (y + 0.5 - ys[0])) / area
                    c = ((xs[1] - xs[0]) * (y + 0.5 - ys[0]) - (x + 0.5 - xs[0]) * (ys[1] - ys[0])) / area
                    weights = (1 - b - c, b, c)
                    if min(weights) < -1e-6:
                        continue
                    z = sum(w * part.positions[i][2] for w, i in zip(weights, face, strict=True))
                    if z <= depth[y * size + x]:
                        continue
                    texel: tuple[int, ...] = part.batch.colour
                    if image is not None:
                        width, height, frames = image
                        u = sum(w * part.uvs[i][0] for w, i in zip(weights, face, strict=True))
                        v = sum(w * part.uvs[i][1] for w, i in zip(weights, face, strict=True))
                        u = 1 - abs(u % 2 - 1) if part.batch.mirror else u % 1
                        at = 4 * (int(v % 1 * height) * width + min(int(u * width), width - 1))
                        texel = tuple(frames[0][at : at + 4])
                    if texel[3] < 128:
                        continue
                    lit = sum(w * s for w, s in zip(weights, shades, strict=True))
                    depth[y * size + x] = z
                    pixel = 4 * (y * size + x)
                    color[pixel : pixel + 4] = bytes([*(min(255, int(t * lit)) for t in texel[:3]), 255])
    return bytes(color)


def repivot(figure: Figure, stray: str, twin: str) -> None:
    """Moves the pivot of `stray` to the mirror of where `twin` hangs on its parent, at the first idle frame.

    The vertices move the other way, so the figure looks as before. The pivot keeps its turn.
    """
    joint, other = figure.joints.index(stray), figure.joints.index(twin)
    if joint in figure.parents:
        raise SourceError(f"{figure.id}: {stray} carries other joints, so its pivot may not move")
    idle = figure.clips["idle_breath"][1][0]
    (at, turn), (x, y, z) = idle[joint], idle[other][0]
    shift = rotate(inverse(turn), minus((-x, y, z), at))
    seen: set[int] = set()
    for _, frames in figure.clips.values():
        for frame in frames:
            if id(frame) not in seen:  # two clips may share their frames
                seen.add(id(frame))
                place, facing = frame[joint]
                frame[joint] = (add(place, rotate(facing, shift)), facing)
    for batch in figure.batches:
        batch.corners[:] = [
            Corner(c.joint, minus(c.position, shift), c.normal, c.uv) if c.joint == joint else c for c in batch.corners
        ]


def keep_shoulder(figure: Figure, side: str) -> None:
    """Gives the vertices of the upper arm of `side` that lie behind its pivot to the chest.

    A figure binds a vertex to one joint. The top ring of an arm then swings up out of the torso when the arm goes back,
    and shows as a loose shell over the shoulder. On the chest the ring stays put and the arm stretches from it.
    """
    pose = figure.rest
    if pose is None:
        pose = figure.clips["idle_breath"][1][0]
    bind = world(figure.parents, pose)
    chest = figure.joints.index(figure.chest)
    chest_at, chest_turn = bind[chest]
    back = inverse(chest_turn)
    arm, forearm = (figure.joints.index(f"{part}_{side}") for part in ("upper_arm", "forearm"))
    at, turn = bind[arm]
    bone = pose[forearm][0]
    across = multiply(back, turn)
    for batch in figure.batches:
        batch.corners[:] = [
            Corner(chest, rotate(back, minus(add(at, rotate(turn, c.position)), chest_at)), rotate(across, c.normal), c.uv)
            if c.joint == arm and sum(a * b for a, b in zip(c.position, bone, strict=True)) < 0 else c
            for c in batch.corners
        ]


def write(pack: Pack, figure: Figure, sources: list[dict[str, Any]]) -> Fighter:
    """Adds the files of the figure to the pack and returns its entry for pack.json."""
    if figure.stray is not None:
        repivot(figure, *figure.stray)
    if figure.shoulder is not None:
        keep_shoulder(figure, figure.shoulder)
    pose = figure.rest
    if pose is None:
        if "idle_breath" not in figure.clips:
            raise SourceError(f"{figure.id} has no idle clip to take its bind pose from")
        pose = figure.clips["idle_breath"][1][0]
    rest = [converted(place, figure.metres) for place in pose]
    bind = world(figure.parents, rest)
    parts = posed(figure, bind)
    images = {}
    for number, (width, height, frames) in sorted(figure.textures.items()):
        if len(frames) != 1:
            raise SourceError(f"texture {number} has {len(frames)} frames, and a figure draws one")
        path = f"textures/{pack.id}/{number:04d}.png"
        data = png(width, height, frames[0])
        if pack.files.get(path) != data:  # an arena of the same pack may hold the texture already
            pack.add(path, data, sources)
        images[number] = path
    base = f"data/{pack.id}/{figure.id}"
    mesh = f"models/{pack.id}/{figure.id}.glb"
    icon = f"images/{pack.id}/{figure.id}.png"
    track_bytes, track_list = clips(figure, f"{base}/clips.bin")
    head = _cloud(figure, parts, figure.joints.index(figure.head))
    for path, data in (
        (mesh, model(figure, parts, bind, rest, images)),
        (f"{base}/rig.json", json_bytes(rig(figure, parts, bind, rest))),
        (f"{base}/ragdoll.json", json_bytes(ragdoll(figure, parts, bind))),
        (f"{base}/clips.bin", track_bytes),
        (f"{base}/clips.json", json_bytes(track_list)),
        (icon, png(ICON, ICON, picture(figure, parts, head))),
    ):
        pack.add(path, data, sources)
    return Fighter(figure.id, figure.title, mesh, tuple(row["name"] for row in track_list["clips"]), icon)
