"""Synthetic model banks for the character tests, built in code."""

import struct
import unittest
from types import ModuleType
from unittest import mock

from core import skin
from core.image import Source
from core.pack import sha256
from tests.made import make_set

IDENTITY = (0, 0, 0, 32767)


def table(stride: int, rows: list[bytes]) -> bytes:
    return struct.pack(">II", stride, len(rows)) + b"".join(rows)


def vertex_block(corners: list[tuple[int, int, int]], planes: bool) -> bytes:
    rows = [struct.pack(">3hH2h3bB", x, y, z, 0, 32 * (x > 0), 32 * (z > 0), 0, -127, 0, 255) for x, y, z in corners]
    body = b"".join(bytes(row[k] for row in rows) for k in range(16)) if planes else b"".join(rows)
    return struct.pack(">II", 16, len(rows)) + body


def texture() -> bytes:
    """A 2 by 2 texture of 4 bit indices: opaque red and clear."""
    palette = struct.pack(">16H", 0xF801, *[0] * 15)
    return make_set([bytes([1, 0, 1, 1, 0, 0, 0, 0]), make_set([b"\x00\x00"]), make_set([palette])])


def rest(places: list[tuple[float, float, float]]) -> bytes:
    return table(20, [struct.pack(">3f4h", *at, *IDENTITY) for at in places])


def pairs(links: list[tuple[int, int]]) -> bytes:
    return table(4, [struct.pack(">HH", *link) for link in links])


def channel_words(channels: list[list[float]]) -> bytes:
    """Raw float channels of the later layout: a sync word, then the floats, packed low bit first into words."""
    value = used = 0
    for channel in channels:
        for number, width in [(123454321, 31), *((struct.unpack(">I", struct.pack(">f", v))[0], 32) for v in channel)]:
            value |= number << used
            used += width
    words = [value >> 32 * i & 0xFFFFFFFF for i in range((used + 31) // 32)]
    return struct.pack(f">{len(words)}I", *words)


def streams(frames: int, positions: list[list[float]], rotations: list[list[float]]) -> bytes:
    head = struct.pack(">iiifii8x", 0, frames, 2, 0.0, len(rotations) // 4, len(positions) // 3)
    return make_set([head, channel_words(positions), channel_words(rotations)])


def source(data: bytes) -> Source:
    return Source(data, {"kind": "n64-z64", "size": len(data), "sha256": sha256(data), "serial": "NTST", "revision": 0})


def cartridge(bank: int, textures: int, model: bytes) -> Source:
    """An image with an object bank and a texture bank of one member each at the given offsets."""
    data = bytearray(textures)
    objects = make_set([model])
    data[bank : bank + len(objects)] = objects
    return source(bytes(data) + make_set([texture()]))


CORNERS = [(-20, 0, 0), (20, 0, 0), (0, 0, 40)]


def shrink(test: unittest.TestCase, module: ModuleType, clips: dict[str, int]) -> None:
    """Points a character module at a synthetic image with the two joints chest and head."""
    names = ["chest", "head"]
    real = skin.Figure

    def small(*args: object, **fields: object) -> skin.Figure:
        fields |= {"hand": "chest", "upper": names[1:], "lower": names[:1], "stray": None, "shoulder": None}  # two joints, no arms
        fields["bodies"] = [skin.Body("chest", 10), skin.Body("head", 2)]
        return real(*args, **fields)  # type: ignore[arg-type]

    patches = [mock.patch.object(skin, "Figure", small)]
    values = {"OBJECTS": 0x100, "TEXTURES": 0x2000, "OBJECT": 0, "CLIPS": clips, "JOINTS": names}
    patches += [mock.patch.object(module, name, value) for name, value in values.items()]
    for patcher in patches:
        patcher.start()
        test.addCleanup(patcher.stop)


def head() -> bytes:
    """A batch header: texture 0, no flags, a full texture scale in words 4 and 5."""
    return struct.pack(">6I", 0, 0, 0, 0, 0x80008000, 0x80008000)
