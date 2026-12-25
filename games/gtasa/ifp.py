"""Reads the ANP3 animation packages of the disc.

A track turns one bone, named by its id, and may move it. A key holds the rotation as four 16 bit numbers over 4096, the
time in sixtieths of a second and, in the moving form, the place as three numbers over 1024.
"""

import math
import struct
from dataclasses import dataclass

from core import SourceError
from core.n64gfx import Quat, Vec, unit

TURNS, MOVES = 3, 4
TICKS = 60


@dataclass(frozen=True)
class Key:
    time: int
    turn: Quat
    at: Vec | None


Animation = dict[int, list[Key]]  # bone id to its keys, in time order


def package(data: bytes) -> list[tuple[str, Animation]]:
    """Name and tracks of each animation, in the order of the file."""
    if data[:4] != b"ANP3":
        raise SourceError("the file is no ANP3 package")
    count = struct.unpack_from("<I", data, 32)[0]
    out, at = [], 36
    try:
        for _ in range(count):
            name, objects = struct.unpack_from("<24sI", data, at)
            at += 36
            tracks: Animation = {}
            for _ in range(objects):
                _, kind, keys, bone = struct.unpack_from("<24sIIi", data, at)
                at += 36
                if kind not in (TURNS, MOVES) or not keys:
                    raise SourceError(f"a track of the frame type {kind} with {keys} keys")
                rows = []
                for _ in range(keys):
                    x, y, z, w, time = struct.unpack_from("<5h", data, at)
                    at += 10
                    place = None
                    if kind == MOVES:
                        a, b, c = struct.unpack_from("<3h", data, at)
                        at += 6
                        place = (a / 1024, b / 1024, c / 1024)
                    rows.append(Key(time, unit((x / 4096, y / 4096, z / 4096, w / 4096)), place))
                tracks[bone] = rows
            out.append((name.split(b"\0")[0].decode("ascii"), tracks))
    except struct.error:
        raise SourceError("the animation package ends early") from None
    return out


def _blend(a: Quat, b: Quat, share: float) -> Quat:
    sign = 1.0 if sum(x * y for x, y in zip(a, b, strict=True)) >= 0 else -1.0
    return unit(tuple(x + (sign * y - x) * share for x, y in zip(a, b, strict=True)))


def sample(keys: list[Key], time: float) -> tuple[Quat, Vec | None]:
    """Rotation and place of a track at a time in ticks. Before the first key and after the last one they hold."""
    after = next((n for n, key in enumerate(keys) if key.time > time), len(keys))
    first, second = keys[max(after - 1, 0)], keys[min(after, len(keys) - 1)]
    span = second.time - first.time
    share = min(max((time - first.time) / span, 0.0), 1.0) if span > 0 else 0.0
    place = first.at
    if first.at is not None and second.at is not None:
        place = tuple(x + (y - x) * share for x, y in zip(first.at, second.at, strict=True))  # type: ignore[assignment]
    return _blend(first.turn, second.turn, share), place


def times(animation: Animation, rate: int) -> list[float]:
    """The time in ticks of every frame at `rate` frames a second, from the start to the last key."""
    end = max(keys[-1].time for keys in animation.values())
    frames = max(math.floor(end * rate / TICKS), 0) + 1
    return [n * TICKS / rate for n in range(frames)]
