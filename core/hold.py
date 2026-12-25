"""The weapon hold: inverse kinematics put the right palm on a grip and the left palm on a foregrip.

Directions and offsets are in the heading of the chest: x is the left of the figure, y is up and z is forward. A lean of
the torso does not tip the weapon. The grip hangs from the right shoulder and the foregrip from the grip, both in lengths
of an arm, so one hold fits figures of any size. A palm is the middle of the vertices of a hand, read from the model, and
`carried` names the joint that moves them.

`hand`: the hand joint carries the palm. Each hand points from its wrist to its palm the way the hold states and keeps
that facing against the heading, so the weapon never rolls with the arm that the source clip had.

`forearm`: the figure draws its hands as the far end of the forearm. The arm reaches with the palm itself, the support
hand keeps the wrist of the rest pose, and the right hand joint, which draws nothing, only carries the weapon.
"""

import json
import math
import struct
from typing import Any

from core import SourceError
from core.n64gfx import Quat, Vec
from core.skin import add, inverse, minus, multiply, rotate, world

# The joints of one arm, from the shoulder to the wrist. A side letter completes each name.
ARM = ("upper_arm", "forearm", "hand")
HAND = 0.08  # metres of a forearm mesh, from its far end, that are the hand


def arm(number: dict[str, int], side: str) -> list[int]:
    names = [f"{part}_{side}" for part in ARM]
    if absent := [name for name in names if name not in number]:
        raise SourceError(f"a figure without the joints {absent} cannot hold a weapon")
    return [number[name] for name in names]


def _dot(a: Vec, b: Vec) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def _scaled(a: Vec, by: float) -> Vec:
    return a[0] * by, a[1] * by, a[2] * by


def _unit(a: Vec) -> Vec:
    length = math.hypot(*a)
    if length < 1e-9:
        raise SourceError("a hold needs a direction, and one of its vectors has no length")
    return _scaled(a, 1 / length)


def _arc(a: Vec, b: Vec) -> Quat:
    """The shortest turn that takes the direction `a` to the direction `b`."""
    a, b = _unit(a), _unit(b)
    w = 1 + _dot(a, b)
    if w < 1e-9:  # opposite: half a turn about any axis across `a`
        axis = _unit((-a[1], a[0], 0.0) if abs(a[2]) < 0.9 else (0.0, -a[2], a[1]))
        return axis[0], axis[1], axis[2], 0.0
    x, y, z = a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]
    length = math.sqrt(x * x + y * y + z * z + w * w)
    return x / length, y / length, z / length, w / length


def _face(parents: list[int], pose: list[Any], joint: int, facing: Quat) -> None:
    """Gives `joint` the facing `facing` in the space of the model."""
    above = world(parents, pose)[parents[joint]][1] if parents[joint] >= 0 else (0.0, 0.0, 0.0, 1.0)
    pose[joint] = (pose[joint][0], multiply(inverse(above), facing))


def _aim(parents: list[int], pose: list[Any], joint: int, child: int, direction: Vec) -> None:
    """Turns `joint` so that `child` lies in `direction` from it."""
    now = world(parents, pose)
    _face(parents, pose, joint, multiply(_arc(minus(now[child][0], now[joint][0]), direction), now[joint][1]))


def _end(parents: list[int], pose: list[Any], joints: list[int], tip: Vec | None) -> Vec:
    """Where the second bone ends: at the hand joint, or at `tip` in the space of the forearm."""
    now = world(parents, pose)
    return now[joints[2]][0] if tip is None else add(now[joints[1]][0], rotate(now[joints[1]][1], tip))


def _reach(parents: list[int], pose: list[Any], joints: list[int], target: Vec, pole: Vec, tip: Vec | None) -> None:
    """Two bone IK: the end of the arm goes to `target`, or as near as the arm is long, and the elbow leans towards
    `pole`. The arm ends at the wrist, or at `tip`."""
    now = world(parents, pose)
    top, middle, end = now[joints[0]][0], now[joints[1]][0], _end(parents, pose, joints, tip)
    first, second = math.dist(top, middle), math.dist(middle, end)
    to = minus(target, top)
    reach = min(max(math.hypot(*to), abs(first - second) + 1e-4), first + second - 1e-4)
    along = _unit(to)
    across = _unit(minus(pole, _scaled(along, _dot(pole, along))))
    angle = math.acos(max(-1.0, min(1.0, (first**2 + reach**2 - second**2) / (2 * first * reach))))
    elbow = add(_scaled(along, first * math.cos(angle)), _scaled(across, first * math.sin(angle)))
    _aim(parents, pose, joints[0], joints[1], elbow)
    bent = world(parents, pose)[joints[1]]
    now_along = minus(_end(parents, pose, joints, tip), bent[0])
    _face(parents, pose, joints[1], multiply(_arc(now_along, minus(_scaled(along, reach), elbow)), bent[1]))


def palms(model: bytes, parents: list[int], names: list[str], rest: list[Any], carried: str) -> list[Vec]:
    """The palm of the right and of the left hand of a skinned model file, each in the space of the joint that carries
    it."""
    length = struct.unpack_from("<I", model, 12)[0]
    document = json.loads(model[20 : 20 + length])
    blob = model[28 + length :]

    def rows(number: int, form: str, width: int) -> list[tuple[Any, ...]]:
        accessor = document["accessors"][number]
        start = document["bufferViews"][accessor["bufferView"]]["byteOffset"]
        end = start + accessor["count"] * width * struct.calcsize(form)
        return list(struct.iter_unpack(f"<{width}{form}", blob[start:end]))

    bind = world(parents, rest)
    number = {name: i for i, name in enumerate(names)}
    vertices: dict[int, list[Vec]] = {}
    for primitive in document["meshes"][0]["primitives"]:
        points = rows(primitive["attributes"]["POSITION"], "f", 3)
        joints = rows(primitive["attributes"]["JOINTS_0"], "H", 4)
        for point, joint in zip(points, joints, strict=True):
            vertices.setdefault(joint[0], []).append((point[0], point[1], point[2]))
    out = []
    for side in "rl":
        _, forearm, hand = arm(number, side)
        if carried == "hand":
            carrier, cloud = hand, vertices.get(hand, [])
        else:
            carrier, cloud = forearm, _tip(vertices.get(forearm, []) + vertices.get(hand, []), bind[forearm][0])
        if not cloud:
            raise SourceError(f"the model has no vertex for the palm that {names[carrier]} carries")
        low, high = ([pick(p[k] for p in cloud) for k in range(3)] for pick in (min, max))
        at, turn = bind[carrier]
        middle = ((low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2)
        out.append(rotate(inverse(turn), minus(middle, at)))
    return out


def _tip(points: list[Vec], elbow: Vec) -> list[Vec]:
    """The far end of a forearm mesh, with what of the hand lies there."""
    far = max((math.dist(p, elbow) for p in points), default=0.0)
    return [p for p in points if math.dist(p, elbow) > far - HAND]


def facings(parents: list[int], names: list[str], rest: list[Any], grasp: list[Vec], spec: dict[str, Any]) -> list[Quat]:
    """The facing of the right and of the left hand against the heading. A hand that carries its palm lays it the way
    `fingers` states. A hand on a forearm that carries the palm keeps the facing of the model."""
    number = {name: i for i, name in enumerate(names)}
    bind = world(parents, rest)
    out = []
    for side, palm, way in zip("rl", grasp, spec["fingers"], strict=True):
        turn = bind[arm(number, side)[2]][1]
        if spec["carried"] == "hand":
            turn = multiply(_arc(rotate(turn, palm), (way[0], way[1], way[2])), turn)
        out.append(turn)
    return out


def seat(parents: list[int], names: list[str], pose: list[Any], grasp: list[Vec], spec: dict[str, Any]) -> Vec:
    """The right palm in the space of the right hand joint in a held `pose`, where the weapon sits."""
    if spec["carried"] == "hand":
        return grasp[0]
    number = {name: i for i, name in enumerate(names)}
    joints = arm(number, "r")
    at, turn = world(parents, pose)[joints[2]]
    return rotate(inverse(turn), minus(_end(parents, pose, joints, grasp[0]), at))


def _yaw(parents: list[int], rest: list[Any], pose: list[Any], joint: int) -> float:
    """How far `joint` has turned about the up axis from its rest, read from its left, which a lean does not tip."""
    lean = multiply(world(parents, pose)[joint][1], inverse(world(parents, rest)[joint][1]))
    level = rotate(lean, (1.0, 0.0, 0.0))
    return math.atan2(-level[2], level[0])


def held(parents: list[int], names: list[str], rest: list[Any], pose: list[Any], grasp: list[Vec],
         spec: dict[str, Any], square: bool) -> list[Any]:
    """`pose` with the weapon in both hands. `rest` and `pose` hold (position, rotation) in the space of the parent, and
    `grasp` the palms of the right and of the left hand. `square` first turns the chest to where the head looks, for a
    clip that twists the torso away from the line of fire."""
    number = {name: i for i, name in enumerate(names)}
    if "chest" not in number:
        raise SourceError("a figure without a chest joint cannot hold a weapon")
    chest = number["chest"]
    trigger, helper = arm(number, "r"), arm(number, "l")
    out = list(pose)
    if square:
        head = number.get("head")
        if head is None:
            raise SourceError("a figure without a head joint cannot square its chest to its look")
        looked = world(parents, out)[head][1]
        half = (_yaw(parents, rest, out, head) - _yaw(parents, rest, out, chest)) / 2
        _face(parents, out, chest, multiply((0.0, math.sin(half), 0.0, math.cos(half)), world(parents, out)[chest][1]))
        _face(parents, out, head, looked)
    yaw = _yaw(parents, rest, out, chest)
    heading = (0.0, math.sin(yaw / 2), 0.0, math.cos(yaw / 2))

    # The chest turns so the support shoulder leads, and the head stays on the line it looked along.
    head = number.get("head")
    looked = None if head is None else world(parents, out)[head][1]
    half = math.radians(-spec["blade"]) / 2
    _face(parents, out, chest, multiply((0.0, math.sin(half), 0.0, math.cos(half)), world(parents, out)[chest][1]))
    if head is not None and looked is not None:
        _face(parents, out, head, looked)

    now = world(parents, out)
    length = math.dist(now[trigger[0]][0], now[trigger[1]][0]) + math.dist(now[trigger[1]][0], now[trigger[2]][0])
    pole = tuple(spec["bend"])
    grip = add(now[trigger[0]][0], rotate(heading, _scaled(tuple(spec["grip"]), length)))
    sockets = (grip, add(grip, rotate(heading, _scaled(tuple(spec["foregrip"]), length))))
    poles = ((-pole[0], pole[1], pole[2]), pole)
    hands = zip((trigger, helper), sockets, poles, grasp, facings(parents, names, rest, grasp, spec), strict=True)
    for joints, socket, lean_to, palm, facing in hands:
        turn = multiply(heading, facing)
        if spec["carried"] == "hand":
            _reach(parents, out, joints, minus(socket, rotate(turn, palm)), rotate(heading, lean_to), None)
            _face(parents, out, joints[2], turn)
            continue
        _reach(parents, out, joints, socket, rotate(heading, lean_to), palm)
        if joints == trigger:
            _face(parents, out, joints[2], turn)
        else:
            out[joints[2]] = (out[joints[2]][0], rest[joints[2]][1])
    return out
