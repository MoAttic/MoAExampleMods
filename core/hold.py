"""The weapon hold: inverse kinematics put the right hand on a grip and the left hand on a foregrip.

Directions and offsets are in the heading of the chest: x is the left of the figure, y is up and z is forward. A lean of
the torso does not tip the weapon. The grip hangs from the right shoulder and the foregrip from the grip, both in lengths
of an arm, so one hold fits figures of any size. Each hand keeps one facing against the heading, taken from the hold of
the rest pose, so the weapon never rolls with the arm that the source clip had.
"""

import math
from typing import Any

from core import SourceError
from core.n64gfx import Quat, Vec
from core.skin import add, inverse, minus, multiply, rotate, world

# The joints of one arm, from the shoulder to the wrist. A side letter completes each name.
ARM = ("upper_arm", "forearm", "hand")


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


def _reach(parents: list[int], pose: list[Any], joints: list[int], target: Vec, pole: Vec) -> None:
    """Two bone IK: the wrist goes to `target`, or as near as the arm is long, and the elbow leans towards `pole`."""
    now = world(parents, pose)
    top, middle, end = (now[joint][0] for joint in joints)
    first, second = math.dist(top, middle), math.dist(middle, end)
    to = minus(target, top)
    reach = min(max(math.hypot(*to), abs(first - second) + 1e-4), first + second - 1e-4)
    along = _unit(to)
    across = _unit(minus(pole, _scaled(along, _dot(pole, along))))
    angle = math.acos(max(-1.0, min(1.0, (first**2 + reach**2 - second**2) / (2 * first * reach))))
    elbow = add(_scaled(along, first * math.cos(angle)), _scaled(across, first * math.sin(angle)))
    _aim(parents, pose, joints[0], joints[1], elbow)
    _aim(parents, pose, joints[1], joints[2], minus(_scaled(along, reach), elbow))


def _arms(parents: list[int], pose: list[Any], number: dict[str, int], heading: Quat,
          spec: dict[str, Any]) -> list[list[int]]:
    """Puts both wrists in place and gives the joints of the right and of the left arm."""
    trigger, helper = arm(number, "r"), arm(number, "l")
    pole = tuple(spec["bend"])
    now = world(parents, pose)
    length = math.dist(now[trigger[0]][0], now[trigger[1]][0]) + math.dist(now[trigger[1]][0], now[trigger[2]][0])
    grip = add(now[trigger[0]][0], rotate(heading, _scaled(tuple(spec["grip"]), length)))
    _reach(parents, pose, trigger, grip, rotate(heading, (-pole[0], pole[1], pole[2])))
    foregrip = add(world(parents, pose)[trigger[2]][0], rotate(heading, _scaled(tuple(spec["foregrip"]), length)))
    _reach(parents, pose, helper, foregrip, rotate(heading, pole))
    return [trigger, helper]


def held(parents: list[int], names: list[str], rest: list[Any], pose: list[Any], spec: dict[str, Any]) -> list[Any]:
    """`pose` with the weapon in both hands. `rest` and `pose` hold (position, rotation) in the space of the parent."""
    number = {name: i for i, name in enumerate(names)}
    if "chest" not in number:
        raise SourceError("a figure without a chest joint cannot hold a weapon")
    chest = number["chest"]
    model = list(rest)
    sides = _arms(parents, model, number, (0.0, 0.0, 0.0, 1.0), spec)
    facings = [world(parents, model)[side[2]][1] for side in sides]

    out = list(pose)
    lean = multiply(world(parents, out)[chest][1], inverse(world(parents, rest)[chest][1]))
    level = rotate(lean, (1.0, 0.0, 0.0))  # the left of the figure stays level when the torso leans
    yaw = math.atan2(-level[2], level[0])
    heading = (0.0, math.sin(yaw / 2), 0.0, math.cos(yaw / 2))
    for joints, facing in zip(_arms(parents, out, number, heading, spec), facings, strict=True):
        _face(parents, out, joints[2], multiply(heading, facing))
    return out
