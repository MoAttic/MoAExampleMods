"""Readers of the Turok 1 cartridge banks: the root set, one level archive and the warp table.

All of it holds for Turok 1 only: the root offset, the slot numbers, the six parts of an archive, tables in byte planes,
every row layout, the 38.272 tile and 5.12 height step of compact rows, their byte boxes in steps of 10.24 and the
quaternion bytes over 127. A later game has to measure its own.
"""

import struct
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.image import Source
from core.sets import plain, spans, table

ROOT = 0x1F00
OBJECTS, TEXTURES, LEVELS, WARPS = 0, 3, 6, 8  # slots of the root set
NONE = 0xFFFF


def kids(raw: bytes) -> list[bytes]:
    """The members of a set that may be packed."""
    raw = plain(raw)
    return [raw[a:b] for a, b in spans(raw)]


def rows(raw: bytes, stride: int) -> list[bytes]:
    """The rows of a table in byte planes. An empty leaf is eight zero bytes. A table may keep 4 more bytes."""
    raw = plain(raw)
    if raw == bytes(8):
        return []
    tail = len(raw) - 8 - stride * int.from_bytes(raw[4:8], "big")
    return table(raw, stride, planes=True, tail=4 if tail == 4 else 0)


class Cart:
    """The banks of the image. `member` also gives the provenance row of what was read."""

    def __init__(self, source: Source) -> None:
        self.source = source
        self.slots = spans(source.data, ROOT)
        self.banks = {slot: spans(source.data, self.slots[slot][0]) for slot in (OBJECTS, TEXTURES, LEVELS)}

    def member(self, slot: int, index: int) -> tuple[bytes, dict[str, Any]]:
        if not 0 <= index < len(self.banks[slot]):
            raise SourceError(f"slot {slot} holds no member {index}")
        start, end = self.banks[slot][index]
        return self.source.data[start:end], self.source.span(start, end, slot=slot, index=index)


@dataclass(frozen=True)
class Placement:
    """One scenery row in source units. A compact row has quarter turns, a static row a quaternion (x, y, z, w)."""

    obj: int
    region: int
    variation: int
    position: tuple[float, float, float]
    scale: tuple[float, float, float]
    turns: int | None
    quat: tuple[float, float, float, float]
    bounds: tuple[float, ...]  # the box that the row stores, low x, y, z then high x, y, z, around its position


def compact(row: bytes) -> Placement:
    scale, obj, region, variation, _, y, bits, _, x, z = struct.unpack_from(">f4HhBBBB", row)
    position = (-38.272 * x if bits & 16 else 38.272 * x, 5.12 * y, -38.272 * z if bits & 32 else 38.272 * z)
    box = struct.unpack_from(">6b", row, 18)
    bounds = tuple(10.24 * box[i] for i in (0, 2, 4, 1, 3, 5))
    return Placement(obj, region, variation, position, (scale,) * 3, bits & 3, (0, 0, 0, 1), bounds)


def static(row: bytes) -> Placement:
    values = struct.unpack(">6f", row[:24])
    bounds = tuple(struct.unpack(">f", row[24 + 2 * i : 26 + 2 * i] + bytes(2))[0] for i in range(6))
    obj, region, variation = struct.unpack_from(">3H", row, 36)
    x, y, z, w = (v / 127 for v in struct.unpack_from(">4b", row, 44))
    return Placement(obj, region, variation, values[:3], values[3:], None, (x, y, z, w), bounds)


@dataclass(frozen=True)
class Level:
    infos: list[bytes]
    vertices: list[tuple[float, float, float]]
    triangles: list[tuple[int, ...]]  # info, flags, three vertices, three neighbours
    placements: list[Placement]
    instances: list[dict[str, Any]]
    pickups: list[dict[str, Any]]
    source: dict[str, Any]


def read_level(cart: Cart, index: int) -> Level:
    raw, row = cart.member(LEVELS, index)
    parts = kids(raw)
    if len(parts) != 6:
        raise SourceError(f"archive {index} holds {len(parts)} parts and not 6")
    geometry = kids(parts[1])
    infos = rows(geometry[0], 72)
    vertices = [tuple(c * 0.029296875 for c in struct.unpack_from(">3i", r)) for r in rows(geometry[1], 16)]
    triangles = [struct.unpack(">8H", r) for r in rows(geometry[2], 16)]
    if any(t[0] >= len(infos) or max(t[2:5]) >= len(vertices) for t in triangles):
        raise SourceError(f"archive {index}: a triangle names no vertex or region info")
    instances = []
    for data in rows(parts[2], 36):
        obj, region, actor, _, _, *floats = struct.unpack(">4HI6f", data)
        entry = {"object": obj, "actor": actor, "region": region, "position": floats[:3], "scale": floats[3:]}
        instances.append(entry)
    placements: list[Placement] = []
    pickups: list[dict[str, Any]] = []
    for cell in kids(parts[4]):
        groups = plain(cell)
        if groups[:4] == bytes(4):  # a set of no members
            continue
        small, large, items = kids(groups)
        placements += [compact(r) for r in rows(small, 24)] + [static(r) for r in rows(large, 48)]
        for data in rows(items, 28):
            x, y, z, radius, obj, region, actor = struct.unpack_from(">4f3H", data)
            pickups.append({"object": obj, "actor": actor, "region": region, "position": [x, y, z], "radius": radius})
    return Level(infos, vertices, triangles, placements, instances, pickups, row)


def read_warps(cart: Cart, archive: int) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    """The warps that lead into the archive, in source units, and the provenance of the warp table."""
    start, end = cart.slots[WARPS]
    keys_raw, rows_raw = kids(cart.source.data[start:end])
    keys = [int.from_bytes(k, "big") for k in table(keys_raw, 4, planes=False)]
    warps = []
    for key, data in zip(keys, table(rows_raw, 20, planes=False), strict=True):
        x, y, z, yaw, where, region = struct.unpack(">4f2H", data)
        if where == archive:
            warps.append({"source": key, "position": [x, y, z], "yaw": yaw, "region": region})
    return warps, cart.source.span(start, end, slot=WARPS)
