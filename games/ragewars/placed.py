"""The still pieces and the light volumes of a Rage Wars level, read from the unpacked pack of the native importer.

`scene_index.bin` lists the sectors of a level. A sector holds five parts: packed pieces, free pieces, simple instances,
light volumes, and for each light volume the list of the pieces that it lights. A record part starts with its record size
and its record count. Then follow all first bytes of the records, all second bytes and so on. Words are little endian.
The member lists are the one part that the importer copies as the cartridge has it, so those are big endian.

The world is y up. A piece is z up, and the game places it with its y and z swapped.
"""

import math
import struct
from dataclasses import dataclass
from itertools import pairwise

from core import SourceError
from core.light_scene import Vec

PACKED = struct.Struct("<if4Hh6b4B")  # value, scale, object, segment, flags, actor, height, box, bits, x, z and padding
FREE = struct.Struct("<i6f6H3HB4bx")  # value, position, scale, box, object, segment, actor, flags, turn
VOLUME = struct.Struct("<9i2i4I3I1I")
HEIGHT = 5.119999886  # world units of one step of a packed height
BOX = 10.23999977  # world units of one step of a packed box
HIDDEN = 0x40  # the flag of a piece that the game never draws
QUARTERS = ((0, 1), (1, 0), (0, -1), (-1, 0))  # sine and cosine of 0 to 3 quarter turns about +y
FAR, SMALL, SHARE, TINT = 2.38418579e-05, 9.31322575e-09, 2 * 4.65661287e-10, 2.37487257e-06  # steps of the light numbers
BALL, BLOCK, CONE = 0, 1, 2  # the shapes of a light volume
VARIANT, VARIATION = 14, 18  # bytes of an actor record: the model, and the frame of its textures
Matrix = list[list[float]]  # three rows of four


@dataclass(frozen=True)
class Piece:
    object: int
    actor: int
    matrix: Matrix  # object units, z up, to world units
    low: Vec
    high: Vec
    hidden: bool


@dataclass(frozen=True)
class Volume:
    shape: int
    into: Matrix  # world units to the volume, which spans -1 to 1
    low: Vec
    high: Vec
    falloff: float
    least: float  # the share of light that a surface gets which faces away
    colour: Vec
    axis: Vec  # the way that the light of a block shines
    darkens: bool
    flickers: bool
    members: frozenset[int] | None  # the pieces of the sector that it lights, or all


@dataclass(frozen=True)
class Sector:
    pieces: list[Piece]
    volumes: list[Volume]


def directory(data: bytes) -> list[bytes]:
    """The parts of a pack directory: a count, that many offsets, and the end."""
    if len(data) < 4:
        raise SourceError("a pack directory has no count")
    count = struct.unpack_from("<I", data)[0]
    if count > len(data) // 4 or 8 + 4 * count > len(data):
        raise SourceError(f"a pack directory of {len(data)} bytes does not hold {count} parts")
    marks = struct.unpack_from(f"<{count + 1}I", data, 4)
    if any(a > b for a, b in pairwise(marks)) or marks[-1] > len(data) or marks[0] < 8 + 4 * count:
        raise SourceError("the parts of a pack directory do not follow each other")
    return [data[a:b] for a, b in pairwise(marks)]


def rows(part: bytes, size: int) -> list[bytes]:
    """The records of a part, whose bytes are stored one plane after the other."""
    if len(part) < 8:
        raise SourceError("a record part has no header")
    stride, count = struct.unpack_from("<2I", part)
    if not count:
        return []
    if stride != size or 8 + stride * count > len(part):
        raise SourceError(f"a part of {len(part)} bytes holds no {count} records of {size} bytes, it says {stride}")
    return [part[8 + n : 8 + stride * count : count] for n in range(count)]


def turned(quat: tuple[float, ...]) -> Matrix:
    """The turn of (x, y, z, w) of any length."""
    x, y, z, w = quat
    length = x * x + y * y + z * z + w * w
    if not length:
        raise SourceError("a piece has no turn")
    n = 2 / length
    return [
        [1 - n * (y * y + z * z), n * (x * y - z * w), n * (x * z + y * w)],
        [n * (x * y + z * w), 1 - n * (x * x + z * z), n * (y * z - x * w)],
        [n * (x * z - y * w), n * (y * z + x * w), 1 - n * (x * x + y * y)],
    ]


def _swapped(turn: Matrix, scale: Vec, place: Vec) -> Matrix:
    """The game scales the three columns of the turn and then swaps the second and the third."""
    return [[turn[r][0] * scale[0], turn[r][2] * scale[2], turn[r][1] * scale[1], place[r]] for r in range(3)]


def packed_piece(record: bytes, spacing: float) -> Piece:
    _, scale, number, _, flags, actor, height, *rest = PACKED.unpack(record)
    box, (bits, x, z, _) = rest[:6], rest[6:]
    place = (x * spacing * (-1 if bits & 0x10 else 1), height * HEIGHT, z * spacing * (-1 if bits & 0x20 else 1))
    s, c = QUARTERS[bits & 3]
    low, high = (
        (place[0] + box[n] * BOX + more, place[1] + box[n + 2] * BOX + more, place[2] + box[n + 4] * BOX + more)
        for n, more in ((0, -0.5), (1, 0.5))
    )
    matrix = _swapped([[c, 0, s], [0, 1, 0], [-s, 0, c]], (scale, scale, scale), place)
    return Piece(number, actor, matrix, low, high, bool(flags & HIDDEN))


def free_piece(record: bytes) -> Piece:
    values = FREE.unpack(record)
    place, scale = values[1:4], values[4:7]
    box = [struct.unpack("<f", struct.pack("<I", half << 16))[0] for half in values[7:13]]
    number, _, actor, flags = values[13:17]
    low, high = (
        (place[0] + box[n] + more, place[1] + box[n + 1] + more, place[2] + box[n + 2] + more)
        for n, more in ((0, -0.5), (3, 0.5))
    )
    return Piece(number, actor, _swapped(turned(values[17:21]), scale, place), low, high, bool(flags & HIDDEN))


def apply(matrix: Matrix, point: Vec, way: bool = False) -> Vec:
    """A point through a matrix, or a direction, which does not move."""
    x, y, z = (r[0] * point[0] + r[1] * point[1] + r[2] * point[2] + (0 if way else r[3]) for r in matrix)
    return x, y, z


def _axis_turn(axis: int, angle: float) -> Matrix:
    """The turn of the game about x, y or z."""
    s, c = math.sin(angle), math.cos(angle)
    a, b = [(1, 2), (2, 0), (0, 1)][axis]
    turn = [[float(r == k) for k in range(3)] for r in range(3)]
    turn[a][a], turn[a][b], turn[b][a], turn[b][b] = c, -s, s, c
    return turn


def _times(a: Matrix, b: Matrix) -> Matrix:
    return [[sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)] for r in range(3)]


def volume(record: bytes, members: frozenset[int] | None) -> Volume | None:
    """A light volume. One that is flat holds no point, so it lights nothing and is none."""
    values = VOLUME.unpack(record)
    x, y, z = (v * FAR for v in values[0:3])
    turn = [v * SMALL for v in values[3:6]]
    wide = [v * FAR for v in values[6:9]]
    falloff, least = (v * SHARE for v in values[9:11])
    shape, darkens, flickers = (values[n] & 0xFF for n in (11, 13, 14))
    red, green, blue = (v * TINT for v in values[15:18])
    axis: Vec = (0.0, 0.0, 0.0)
    if shape == BLOCK:
        axis = apply([[*r, 0.0] for r in _times(_axis_turn(1, turn[1]), _axis_turn(2, turn[0]))], (0, -1, 0))
        turn = [0.0, 0.0, 0.0]
    if not all(wide):
        return None
    about = _times(_axis_turn(0, turn[0]), _times(_axis_turn(1, turn[1]), _axis_turn(2, turn[2])))
    reach = [sum(abs(about[r][k] * wide[k]) for k in range(3)) for r in range(3)]
    into = [[about[r][k] / wide[k] for r in range(3)] for k in range(3)]
    into = [[*row, -(row[0] * x + row[1] * y + row[2] * z)] for row in into]
    return Volume(shape, into, (x - reach[0], y - reach[1], z - reach[2]), (x + reach[0], y + reach[1], z + reach[2]),
                  falloff, least, (red, green, blue), axis, bool(darkens), bool(flickers), members)


def _number(stored: int) -> int:
    """The number of a piece in its sector. The game takes off one of three marks, the largest that fits."""
    return stored - next((mark for mark in (6000, 4000, 2000) if stored >= mark), 0)


def _members(part: bytes, count: int) -> list[frozenset[int]]:
    """The pieces of each light volume. The game walks the lists from the last one, so the first volume has the last list."""
    lists = directory(part) if len(part) >= 4 else []
    if not lists:
        return [frozenset()] * count
    if len(lists) != count:
        raise SourceError(f"{count} light volumes have {len(lists)} member lists")
    found = []
    for one in reversed(lists):
        size = struct.unpack_from(">H", one)[0] if len(one) >= 2 else 0
        if size and 2 + 2 * size > len(one):
            raise SourceError("a member list of a light volume ends early")
        found.append(frozenset(_number(n) for n in struct.unpack_from(f">{size}h", one, 2)) if size else frozenset())
    return found


def sector(data: bytes, spacing: float) -> Sector:
    """One sector. A sector without parts is empty space."""
    parts = directory(data)
    if not parts:
        return Sector([], [])
    if len(parts) != 5:
        raise SourceError(f"a sector has {len(parts)} parts and not 5")
    pieces = [packed_piece(r, spacing) for r in rows(parts[0], PACKED.size)]
    pieces += [free_piece(r) for r in rows(parts[1], FREE.size)]
    records = rows(parts[3], VOLUME.size)
    chosen = [bool(VOLUME.unpack(r)[18] & 0xFF) for r in records]
    members = _members(parts[4], len(records)) if any(chosen) else [frozenset()] * len(records)
    volumes = [volume(r, m if c else None) for r, m, c in zip(records, members, chosen, strict=True)]
    return Sector(pieces, [v for v in volumes if v])


def sectors(info: bytes, index: bytes) -> list[Sector]:
    """The sectors of a level from `level_info.bin` and `scene_index.bin`."""
    if len(info) < 4:
        raise SourceError("the level has no grid distance")
    spacing = struct.unpack_from("<f", info)[0]
    if not math.isfinite(spacing) or spacing <= 0:
        raise SourceError(f"{spacing} is no grid distance")
    return [sector(part, spacing) for part in directory(index)]


def look(actors: list[bytes], piece: Piece) -> tuple[int, int]:
    """The model variant and the texture variation that the actor record of a piece names. Variant -1 draws nothing."""
    if piece.actor >= len(actors) or len(actors[piece.actor]) <= VARIATION:
        raise SourceError(f"object {piece.object} names actor {piece.actor}, which the pack does not hold")
    record = actors[piece.actor]
    return struct.unpack_from("b", record, VARIANT)[0], struct.unpack_from("b", record, VARIATION)[0]
