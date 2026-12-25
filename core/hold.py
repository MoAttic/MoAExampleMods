"""The weapon hold: both arms of a pose are set so that the right hand grips a weapon and the left hand supports it.

Directions and offsets are in the heading of the chest: x is the left of the figure, y is up and z is forward. A lean of
the torso does not tip the weapon. The right hand is where the weapon sits, so it keeps the wrist of the rest pose. The
left arm reaches for a point beside the right hand, as far as its own length lets it.
"""

import math
from typing import Any

from core import SourceError
from core.n64gfx import Vec
from core.skin import World, add, inverse, minus, multiply, rotate, world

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


def _arc(a: Vec, b: Vec) -> tuple[float, float, float, float]:
    """The shortest turn that takes the direction `a` to the direction `b`."""
    a, b = _unit(a), _unit(b)
    w = 1 + _dot(a, b)
    if w < 1e-9:  # opposite: half a turn about any axis across `a`
        axis = _unit((-a[1], a[0], 0.0) if abs(a[2]) < 0.9 else (0.0, -a[2], a[1]))
        return axis[0], axis[1], axis[2], 0.0
    x, y, z = a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]
    length = math.sqrt(x * x + y * y + z * z + w * w)
    return x / length, y / length, z / length, w / length


def _aim(parents: list[int], pose: list[Any], joint: int, child: int, direction: Vec) -> None:
    """Turns `joint` so that `child` lies in `direction` from it."""
    now: World = world(parents, pose)
    turned = multiply(_arc(minus(now[child][0], now[joint][0]), direction), now[joint][1])
    above = now[parents[joint]][1] if parents[joint] >= 0 else (0.0, 0.0, 0.0, 1.0)
    pose[joint] = (pose[joint][0], multiply(inverse(above), turned))


def held(parents: list[int], names: list[str], rest: list[Any], pose: list[Any], spec: dict[str, Any]) -> list[Any]:
    """`pose` with the weapon in both hands. `rest` and `pose` hold (position, rotation) in the space of the parent."""
    number = {name: i for i, name in enumerate(names)}
    if "chest" not in number:
        raise SourceError("a figure without a chest joint cannot hold a weapon")
    trigger, helper = arm(number, "r"), arm(number, "l")
    chest = number["chest"]
    out = list(pose)
    lean = multiply(world(parents, out)[chest][1], inverse(world(parents, rest)[chest][1]))
    side = rotate(lean, (1.0, 0.0, 0.0))  # the left of the figure stays level when the torso leans
    yaw = math.atan2(-side[2], side[0])
    heading = (0.0, math.sin(yaw / 2), 0.0, math.cos(yaw / 2))

    _aim(parents, out, trigger[0], trigger[1], rotate(heading, tuple(spec["shoulder"])))
    _aim(parents, out, trigger[1], trigger[2], rotate(heading, tuple(spec["wrist"])))
    out[trigger[2]] = (out[trigger[2]][0], rest[trigger[2]][1])

    now = world(parents, out)
    top, middle, end = (now[joint][0] for joint in helper)
    first, second = math.dist(top, middle), math.dist(middle, end)
    to = minus(add(now[trigger[2]][0], rotate(heading, tuple(spec["support"]))), top)
    reach = min(max(math.hypot(*to), abs(first - second) + 1e-4), first + second - 1e-4)
    along = _unit(to)
    pole = rotate(heading, tuple(spec["bend"]))
    across = _unit(minus(pole, _scaled(along, _dot(pole, along))))
    angle = math.acos(max(-1.0, min(1.0, (first**2 + reach**2 - second**2) / (2 * first * reach))))
    elbow = add(_scaled(along, first * math.cos(angle)), _scaled(across, first * math.sin(angle)))
    _aim(parents, out, helper[0], helper[1], elbow)
    _aim(parents, out, helper[1], helper[2], minus(_scaled(along, reach), elbow))
    out[helper[2]] = (out[helper[2]][0], rest[helper[2]][1])
    return out
