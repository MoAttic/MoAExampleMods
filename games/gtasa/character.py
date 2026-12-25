"""The skinned figures of this game, put together from the meshes and animations of the disc.

The player is made of body parts: each has its own mesh and its own bind matrices over one skeleton, and a piece of
clothing lies on the skin under it where its texture is clear. The disc has z up and its clips face +y, so the root of
every pose turns half round to face -y, the form that the figure writer reads. The feet of the bind pose stand at 0.
"""

import math
from dataclasses import dataclass

from core import SourceError, skin
from core.n64gfx import Batch, Corner, Place, Quat, Vec, unit
from games.gtasa import ifp, rw

# Bone id of the game to the joint name of the pack. A skeleton may hold a part of them.
JOINTS = {
    0: "root", 1: "pelvis", 2: "spine", 3: "chest", 4: "neck", 5: "head", 303: "head_end", 8: "jaw", 6: "brow_l",
    7: "brow_r", 31: "clavicle_l", 32: "upper_arm_l", 33: "forearm_l", 34: "hand_l", 35: "finger_l", 36: "finger_tip_l",
    304: "finger_end_l", 302: "breast_l", 21: "clavicle_r", 22: "upper_arm_r", 23: "forearm_r", 24: "hand_r",
    25: "finger_r", 26: "finger_tip_r", 305: "finger_end_r", 301: "breast_r", 201: "belly", 41: "thigh_l",
    42: "shin_l", 43: "foot_l", 44: "toe_l", 306: "toe_end_l", 51: "thigh_r", 52: "shin_r", 53: "foot_r", 54: "toe_r",
    307: "toe_end_r",
}
# The two helper bones of the upper arms. Their tracks are made for another bind pose and fold the chest of the player,
# so they keep the bind pose.
STILL = frozenset({301, 302})
IDLE = "idle_breath"


@dataclass(frozen=True)
class Motion:
    """One clip of the pack: its number in its package and the tracks of the game."""

    number: int
    tracks: ifp.Animation


def _quat(r: list[list[float]]) -> Quat:
    """The rotation of a matrix of rows that turns column vectors."""
    trace = r[0][0] + r[1][1] + r[2][2]
    if trace > 0:
        s = 2 * math.sqrt(trace + 1)
        return unit(((r[2][1] - r[1][2]) / s, (r[0][2] - r[2][0]) / s, (r[1][0] - r[0][1]) / s, s / 4))
    i = max(range(3), key=lambda k: r[k][k])
    j, k = (i + 1) % 3, (i + 2) % 3
    s = 2 * math.sqrt(max(r[i][i] - r[j][j] - r[k][k] + 1, 0))
    out = [0.0, 0.0, 0.0, (r[k][j] - r[j][k]) / s]
    out[i], out[j], out[k] = s / 4, (r[j][i] + r[i][j]) / s, (r[k][i] + r[i][k]) / s
    return unit(tuple(out))


def _bone_point(inverse: tuple[float, ...], p: Vec, move: float = 1.0) -> Vec:
    """A model space point, or a direction with `move` 0, in the space of a bone."""
    x, y, z = (sum(inverse[4 * row + axis] * p[row] for row in range(3)) + move * inverse[12 + axis] for axis in range(3))
    return x, y, z


def world_bind(inverse: tuple[float, ...]) -> Place:
    """Where a bone stands in the bind pose. The fourth number of each row of the matrix is not part of it."""
    back = [[inverse[4 * row + axis] for axis in range(3)] for row in range(3)]  # the rows are the inverse of the rotation
    at = tuple(-sum(back[row][k] * inverse[12 + k] for k in range(3)) for row in range(3))
    return (at[0], at[1], at[2]), _quat(back)


def local_rest(bones: list[rw.Bone]) -> list[Place]:
    """The bind pose of each bone in the space of its parent. A root stays in model space."""
    world = [world_bind(bone.inverse) for bone in bones]
    out = []
    for bone, (at, turn) in zip(bones, world, strict=True):
        if bone.parent >= 0:
            base, up = world[bone.parent]
            back = skin.inverse(up)
            at, turn = skin.rotate(back, skin.minus(at, base)), unit(skin.multiply(back, turn))
        out.append((at, turn))
    return out


def turned_root(place: Place) -> Place:
    """A place of the root bone in a clip, turned half round."""
    (x, y, z), turn = place
    return (-x, -y, z), unit(skin.multiply((0.0, 0.0, 1.0, 0.0), turn))


def pose(bones: list[rw.Bone], under: list[Place], tracks: ifp.Animation, time: float) -> list[Place]:
    """`under` with every bone that has a track set as the track says at `time`."""
    out = []
    for bone, (at, turn) in zip(bones, under, strict=True):
        if bone.id in tracks and bone.id not in STILL:
            turn, moved = ifp.sample(tracks[bone.id], time)
            at = moved or at
            if bone.parent < 0:
                at, turn = turned_root((at, turn))
        out.append((at, turn))
    return out


def frames(bones: list[rw.Bone], under: list[Place], motion: Motion, loop: bool) -> list[list[Place]]:
    """The clip at the rate of the pack, over `under`. A loop loses the way that its root walks, so it runs on the spot."""
    if not motion.tracks:
        raise SourceError(f"animation {motion.number} has no tracks")
    out = [pose(bones, under, motion.tracks, time) for time in ifp.times(motion.tracks, skin.RATE)]
    if loop and len(out) > 1:
        first, last = out[0][0][0], out[-1][0][0]
        for n, places in enumerate(out):
            (x, y, z), turn = places[0]
            share = n / (len(out) - 1)
            places[0] = (x - (last[0] - first[0]) * share, y - (last[1] - first[1]) * share, z), turn
    return out


def _lifted(places: list[Place], lift: float) -> list[Place]:
    (x, y, z), turn = places[0]
    return [((x, y, z + lift), turn), *places[1:]]


def batch(mesh: rw.Mesh, texture: int) -> Batch:
    """One mesh with its corners in the space of the bone that each follows."""
    corners = []
    for point, normal, uv, joint in zip(mesh.positions, mesh.normals, mesh.uvs, mesh.joints, strict=True):
        inverse = mesh.bones[joint].inverse
        corners.append(Corner(joint, _bone_point(inverse, point), _bone_point(inverse, normal, 0), uv))
    return Batch(texture, (255, 255, 255, 255), False, corners, list(mesh.faces))


def cover(under: tuple[int, int, bytes], over: tuple[int, int, bytes]) -> tuple[int, int, bytes]:
    """Lays clothing on skin by the alpha of the clothing. The result is opaque."""
    if under[:2] != over[:2]:
        raise SourceError(f"a piece of {over[0]} by {over[1]} does not fit a skin of {under[0]} by {under[1]}")
    out = bytearray()
    for at in range(0, len(over[2]), 4):
        share = over[2][at + 3]
        out += bytes((over[2][at + k] * share + under[2][at + k] * (255 - share) + 127) // 255 for k in range(3))
        out.append(255)
    return under[0], under[1], bytes(out)


def _bodies() -> list[skin.Body]:
    out = [
        skin.Body("pelvis", 10, swing=0, twist=0),
        skin.Body("chest", 18, swing=0.6, strength=0.8),
        skin.Body("head", 4.5, swing=0.7),
    ]
    for side in "lr":
        out += [
            skin.Body(f"upper_arm_{side}", 1.8, swing=1.4, twist=0.8),
            skin.Body(f"forearm_{side}", 1.2, hinge=True, swing=0, twist=1.3),
            skin.Body(f"hand_{side}", 0.5, swing=0.6),
            skin.Body(f"thigh_{side}", 7.5, swing=1.1),
            skin.Body(f"shin_{side}", 3.5, hinge=True, swing=0, twist=1.3),
            skin.Body(f"foot_{side}", 1, swing=0.5),
        ]
    return out


def figure(
    ident: str, title: str, parts: list[tuple[rw.Mesh, int]], textures: dict[int, tuple[int, int, bytes]],
    motions: dict[str, Motion],
) -> skin.Figure:
    """A figure of metres from the parts, each with the number of its texture. All parts share one skeleton.

    Each clip lies over the first frame of the idle clip, so a clip of the upper body keeps the legs standing.
    """
    bones = parts[0][0].bones
    for mesh, _ in parts:
        if [(b.id, b.parent) for b in mesh.bones] != [(b.id, b.parent) for b in bones]:
            raise SourceError("the parts do not share one skeleton")
    if unknown := [b.id for b in bones if b.id not in JOINTS]:
        raise SourceError(f"the bones {unknown} have no joint name")
    if IDLE not in motions or 0 not in motions[IDLE].tracks:
        raise SourceError(f"{ident} has no idle clip that places the root")
    names = [JOINTS[b.id] for b in bones]
    parents = [b.parent for b in bones]

    def below(top: str) -> list[str]:
        out = []
        for i, name in enumerate(names):
            at = i
            while at >= 0 and names[at] != top:
                at = parents[at]
            if at >= 0:
                out.append(name)
        return out

    rest = local_rest(bones)
    # The mesh stands in model space and the clips turn its root, so the bind pose takes the root of the idle clip.
    rest[0] = pose(bones, rest, motions[IDLE].tracks, 0)[0]
    idle = pose(bones, rest, motions[IDLE].tracks, 0)
    made = skin.Figure(
        ident, title, 1.0, names, parents, [batch(mesh, number) for mesh, number in parts],
        {number: (w, h, [rgba]) for number, (w, h, rgba) in textures.items()}, {},
        hand="hand_r", head="head", chest="chest", upper=below("spine"), lower=below("thigh_l") + below("thigh_r"),
        bodies=_bodies(), rest=rest, pixel_uvs=False,
    )
    bind = skin.world(parents, [skin.converted(place, 1.0) for place in rest])
    lift = -min(p[1] for part in skin.posed(made, bind) for p in part.positions)
    made.rest = _lifted(rest, lift)
    for name, motion in motions.items():
        clip = frames(bones, idle, motion, name in skin.LOOPS)
        if name == "portrait":
            clip = clip[:1]
        made.clips[name] = (motion.number, [_lifted(places, lift) for places in clip])
    return made
