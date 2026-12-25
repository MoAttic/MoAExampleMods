"""The cartridge tables of a Turok 3 level archive and of the objects and actors that it places.

A level archive is a set of 15 parts. Part 3 holds the instances, part 5 a set of grid cells, part 9 the nav points and
part 10 the nav links. A cell holds five tables: the second one places scenery and the third one pickups. The others are
not read. The triangles of part 1 are region planes, some of them inside lift shafts, so the walked level comes from
part 4 of the placed objects.
"""

import struct
from dataclasses import dataclass
from typing import Any

from core import SourceError, n64gfx, skin
from core.image import Source
from core.sets import members, plain, spans, table

LEVELS, OBJECTS, TEXTURES = 0x01C2A584, 0x00DD5A0C, 0x0170486C
ACTORS = (0x016FFD4C, 0x017041DC)  # one packed set
PARTS, PLAYER, PLATFORM = 15, 11, 2  # parts of a level, then actor types
# The flag, in the second word of an actor, of scenery that is solid and never drawn. The game leaves it out when it lists
# what to draw. Level makers stretched crates and beams into walls that a player can not see.
HIDDEN = 0x1000
TICKS = 15  # actor times are counted in fifteenths of a second
FLAG_WORD, COLOUR_WORD = 1, 3  # words of a batch header: the mirror flag, and the colour of a batch without a texture
REGION_STRIDE = 136  # part 1, table 0: one record of fog for each region
# The light block that the game hands to the chip for a level: an ambient colour and one directional light.
WORLD_LIGHT = (0x00103F20, 0x00103F38)
NO_COLLISION = bytes.fromhex("ffffffff00000000")  # the one leaf of part 4 of an object without collision

Vec = tuple[float, float, float]
Triangle = tuple[Vec, Vec, Vec]


@dataclass(frozen=True)
class Static:
    object: int
    actor: int
    position: Vec
    scale: Vec
    quat: tuple[int, int, int, int]
    bounds: tuple[float, ...]  # low and high corner around the position, cut to the upper half of each float


@dataclass(frozen=True)
class Instance:
    object: int
    actor: int
    position: Vec
    scale: Vec
    yaw: int  # half turns over 32767


@dataclass(frozen=True)
class Pickup:
    object: int
    actor: int
    position: Vec
    radius: float


@dataclass(frozen=True)
class Archive:
    statics: list[Static]
    instances: list[Instance]
    pickups: list[Pickup]
    points: list[Vec]
    links: list[tuple[int, int, int]]  # two point numbers and the source kind
    source: dict[str, Any]


@dataclass(frozen=True)
class Actor:
    type: int
    rise: float  # source units that a platform moves up, negative for down
    slide: float
    seconds: float  # of one move
    delays: tuple[float, float]  # seconds before it goes and before it returns


def _rows(part: bytes, stride: int, planes: bool = True) -> list[bytes]:
    """The rows of one table member. An empty one is an 8 byte marker."""
    data = plain(part)
    return [] if len(data) == 8 else table(data, stride, planes)


def read_archive(source: Source, number: int) -> Archive:
    start, end = spans(source.data, LEVELS)[number]
    parts = members(source.data[start:end])
    if len(parts) != PARTS:
        raise SourceError(f"level {number} has {len(parts)} parts and not {PARTS}")
    statics, pickups = [], []
    for cell in members(parts[5]):
        if len(plain(cell)) == 8:
            continue
        _, scenery, items, _, _ = members(cell)
        for row in _rows(scenery, 56):
            x, y, z, a, b, c = struct.unpack_from(">6f", row, 4)
            bounds = tuple(struct.unpack(">f", row[at : at + 2] + bytes(2))[0] for at in range(0x1C, 0x28, 2))
            quat = struct.unpack_from(">4b", row, 0x2F)
            thing, actor = struct.unpack_from(">H", row, 0x28)[0], struct.unpack_from(">H", row, 0x2C)[0]
            statics.append(Static(thing, actor, (x, y, z), (a, b, c), quat, bounds))
        for row in _rows(items, 32):
            x, y, z, radius = struct.unpack_from(">4f", row, 4)
            thing, actor = struct.unpack_from(">H", row, 0x14)[0], struct.unpack_from(">H", row, 0x1C)[0]
            pickups.append(Pickup(thing, actor, (x, y, z), radius))
    instances = []
    for row in _rows(parts[3], 40):
        x, y, z, a, b, c = struct.unpack_from(">6f", row, 4)
        thing, actor = struct.unpack_from(">H", row, 0x1C)[0], struct.unpack_from(">H", row, 0x22)[0]
        instances.append(Instance(thing, actor, (x, y, z), (a, b, c), struct.unpack_from(">h", row, 0x24)[0]))
    points = [struct.unpack_from(">3f", row) for row in _rows(parts[9], 48, planes=False)]
    links = [struct.unpack_from(">HHB", row) for row in _rows(parts[10], 6, planes=False)]
    return Archive(statics, instances, pickups, points, links, source.span(start, end, slot=5, index=number))


def read_regions(source: Source, number: int) -> tuple[list[bytes], dict[str, Any]]:
    """The region records of one level archive."""
    start, end = spans(source.data, LEVELS)[number]
    parts = members(source.data[start:end])
    if len(parts) != PARTS:
        raise SourceError(f"level {number} has {len(parts)} parts and not {PARTS}")
    rows = _rows(members(parts[1])[0], REGION_STRIDE)
    return rows, source.span(start, end, slot=5, index=number)


class Actors:
    def __init__(self, source: Source) -> None:
        self.records = members(source.data[ACTORS[0] : ACTORS[1]])
        self.source = source.span(*ACTORS, slot=1)

    def hidden(self, number: int) -> bool:
        return bool(struct.unpack_from(">I", self.records[number], 4)[0] & HIDDEN)

    def read(self, number: int) -> Actor:
        record = self.records[number]
        kind = struct.unpack_from(">I", record)[0]
        if kind != PLATFORM:
            return Actor(kind, 0, 0, 0, (0, 0))
        if len(record) != 120:
            raise SourceError(f"platform actor {number} holds {len(record)} bytes and not 120")
        rise, slide = struct.unpack_from(">2f", record, 0x44)
        move = struct.unpack_from(">f", record, 0x50)[0]
        go, back = struct.unpack_from(">2f", record, 0x64)
        return Actor(kind, rise, slide, move / TICKS, (go / TICKS, back / TICKS))


@dataclass(frozen=True)
class Model:
    batches: list[n64gfx.Batch]  # posed: positions and normals are in object units, z up
    solid: list[tuple[Triangle, int]]  # collision triangles with their surface number, in object units
    source: dict[str, Any]


def _pose(mesh: list[bytes], animations: bytes) -> list[tuple[Vec, n64gfx.Quat]]:
    """Where each node stands in the start of the first clip. An object without clips has no offsets."""
    if len(plain(animations)) == 8:
        return []
    stride, count = struct.unpack_from(">II", mesh[4])
    parents = [-1 if row == 0xFF else row for row in (mesh[4][8 + i * stride + 100] for i in range(count))]
    places = n64gfx.rest_places(plain(members(members(animations)[0])[2]))
    return skin.world(parents, places)


def _posed(batch: n64gfx.Batch, pose: list[tuple[Vec, n64gfx.Quat]]) -> n64gfx.Batch:
    corners = []
    for corner in batch.corners:
        at, turn = pose[corner.joint]
        position = skin.add(at, skin.rotate(turn, corner.position))
        corners.append(n64gfx.Corner(corner.joint, position, skin.rotate(turn, corner.normal), corner.uv))
    return n64gfx.Batch(batch.texture, batch.colour, batch.mirror, corners, batch.faces)


def _solid(part: bytes, number: int) -> list[tuple[Triangle, int]]:
    poses = members(part)
    if len(poses) != 1:
        raise SourceError(f"object {number} has {len(poses)} collision poses and is no still scenery")
    leaves = members(poses[0])
    if leaves == [NO_COLLISION]:
        return []
    if len(leaves) != 7:
        raise SourceError(f"object {number} has {len(leaves)} collision leaves and not 7")
    faces, points = leaves[1], leaves[2]
    vertex_count, face_count = (struct.unpack_from(">I", leaves[i])[0] for i in (5, 6))
    vertices = [struct.unpack_from(">3f", points, 12 * i) for i in range(vertex_count)]
    out = []
    for i in range(face_count):
        a, b, c, surface = struct.unpack_from(">4H", faces, 16 * i)
        out.append(((vertices[a], vertices[b], vertices[c]), surface))
    return out


def read_model(source: Source, number: int) -> Model:
    """The first variant of an object."""
    start, end = spans(source.data, OBJECTS)[number]
    parts = members(source.data[start:end])
    geometry = members(parts[1])
    mesh = [plain(part) for part in members(geometry[0])]
    batches = n64gfx.later_batches(n64gfx.vertices(mesh[0], planes=False), members(geometry[1]), FLAG_WORD, COLOUR_WORD)
    solid = _solid(parts[4], number)
    if pose := _pose(mesh, parts[2]):
        moved = any(any(abs(v) > 0.5 for v in at) or abs(turn[3]) < 0.999 for at, turn in pose)
        if solid and moved:
            raise SourceError(f"object {number} has collision and a moved rest pose, a pair that is not proved")
        batches = [_posed(batch, pose) for batch in batches]
    return Model(batches, solid, source.span(start, end, slot=0, index=number))


def read_texture(source: Source, number: int) -> tuple[tuple[int, int, list[bytes]], dict[str, Any]]:
    start, end = spans(source.data, TEXTURES)[number]
    return n64gfx.texture(source.data[start:end]), source.span(start, end, slot=3, index=number)
