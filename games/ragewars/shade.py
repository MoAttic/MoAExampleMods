"""The light that Rage Wars gives a vertex of a still piece: its baked colour and the light volumes around it.

A result is the byte that the game multiplies a texel with, 255 for the whole texel. The game lets some volumes flicker
around that value. The value here is the one it rests on. The brightness setting of the player stays at its default.
"""

import math
import struct
from collections.abc import Sequence

from core import SourceError
from core.light_scene import Vec
from games.ragewars.placed import BALL, BLOCK, CONE, Piece, Sector, Volume, apply

DARKEST, BRIGHTEST = 5.0, 255.0
MOST = 64  # volumes that light one piece
STEPS = 64  # steps of the game's tables of distances
AMBIENT = 0.2196078598  # the share of the level's own sun that every side gets
SUN = 17  # where `level_info.bin` holds the way to the sun, three signed bytes


def _unit(v: Vec) -> Vec:
    length = math.hypot(*v)
    return (v[0] / length, v[1] / length, v[2] / length) if length else v


def around(sector: Sector, number: int) -> list[Volume]:
    """The volumes that touch the box of a piece and light it, in their order."""
    piece = sector.pieces[number]
    return [
        v for v in sector.volumes
        if all(piece.high[k] > v.low[k] and piece.low[k] < v.high[k] for k in (0, 1, 2))
        and (v.members is None or number in v.members)
    ][:MOST]


def reaches(volume: Volume, place: Vec, normal: Vec) -> float:
    """The share of the light of a volume that a vertex gets, below 0 for a volume that darkens."""
    if not all(volume.low[k] <= place[k] < volume.high[k] for k in (0, 1, 2)):
        return 0.0
    local = apply(volume.into, place)
    if not all(-1 < v < 1 for v in local):
        return 0.0
    away, way = 0.0, _unit(local)
    if volume.shape == BALL:
        square = sum(v * v for v in local)
        if square > 1:
            return 0.0
        away = math.sqrt(math.sqrt(int(square * STEPS) / STEPS))
    elif volume.shape == CONE:
        square = local[1] * local[1] + local[2] * local[2]
        if local[0] <= 0 or square > local[0] * local[0]:
            return 0.0
        away = math.sqrt(int(square * STEPS) / STEPS) / local[0]
    elif volume.shape == BLOCK:
        away, way = max(map(abs, local)), _unit(volume.axis)
    near = 1 - away
    amount = near / volume.falloff if near < volume.falloff else 1.0
    facing = _unit(apply(volume.into, normal, way=True))
    towards = max(0.0, -sum(a * b for a, b in zip(way, facing, strict=True)))
    amount = max(0.0, amount * (volume.least + towards * (1 - volume.least)))
    return -amount if volume.darkens else amount


def sun(info: bytes) -> Vec:
    """The way to the sun of a level, which lights it only when no sector holds a light volume."""
    if len(info) < SUN + 3:
        raise SourceError("the level names no sun")
    x, y, z = struct.unpack_from("3b", info, SUN)
    return _unit((x, y, z))


def shade(baked: Sequence[float], place: Vec, normal: Vec, volumes: list[Volume], day: Vec | None) -> tuple[int, int, int]:
    """The colour of a vertex. `baked` counts in bytes. `normal` has the length of the stored bytes, 127 for a whole one."""
    total = list(baked[:3])
    if day is not None:
        grey = (max(0.0, sum(a * b for a, b in zip(normal, day, strict=True))) + AMBIENT) * 255
        total = [v + grey for v in total]
    for volume in volumes:
        amount = reaches(volume, place, normal)
        if amount:
            total = [v + c * amount for v, c in zip(total, volume.colour, strict=True)]
    r, g, b = (int(min(BRIGHTEST, max(DARKEST, v))) for v in total)
    return r, g, b


def lights(sector: Sector, number: int, piece: Piece, corners: Sequence[tuple[Vec, Vec, Sequence[float]]],
           day: Vec | None) -> list[tuple[int, int, int]]:
    """The colours of the vertices of one piece. A corner is a position and a normal of the object, and its baked colour."""
    volumes = around(sector, number)
    found = []
    for place, normal, baked in corners:
        x, y, z = (v * 127 for v in normal)
        found.append(shade(baked, apply(piece.matrix, place), apply(piece.matrix, (x, y, z), way=True), volumes, day))
    return found
