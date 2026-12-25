"""Writers of glTF binary, PNG and JSON. Equal input gives equal bytes on every machine.

The PNG writer stores its pixels without compression, because two builds of zlib may pack the same pixels differently.
"""

import json
import math
import struct
import sys
import zlib
from array import array
from collections.abc import Sequence
from typing import Any

from core import SourceError

COMPONENTS = {"f32": ("f", 5126), "u32": ("I", 5125), "u16": ("H", 5123), "u8": ("B", 5121)}
WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}
VERTICES, INDICES = 34962, 34963


def json_bytes(value: Any, indent: int | None = 1) -> bytes:
    separators = (",", ":") if indent is None else None
    return (json.dumps(value, indent=indent, separators=separators, sort_keys=True, allow_nan=False) + "\n").encode()


class Glb:
    """One glTF 2.0 file under construction. `add` returns the number of the new accessor."""

    def __init__(self) -> None:
        self.blob = bytearray()
        self.views: list[dict[str, Any]] = []
        self.accessors: list[dict[str, Any]] = []

    def add(self, values: Sequence[float], width: str, form: str = "f32", target: int = VERTICES) -> int:
        """Appends flat numbers, such as x, y, z, x, y, z for VEC3."""
        code, component = COMPONENTS[form]
        size = WIDTHS[width]
        if not values or len(values) % size:
            raise SourceError(f"{len(values)} numbers do not fill {width}")
        if form == "f32" and not all(map(math.isfinite, values)):
            raise SourceError("a vertex number is not finite")
        try:
            data = array(code, values)
        except (OverflowError, TypeError) as error:
            raise SourceError(f"a number does not fit {form}") from error
        if sys.byteorder == "big":
            data.byteswap()
        self.blob += b"\0" * (-len(self.blob) % 4)
        self.views.append({"buffer": 0, "byteOffset": len(self.blob), "byteLength": len(data.tobytes()), "target": target})
        self.blob += data.tobytes()
        accessor = {"bufferView": len(self.views) - 1, "componentType": component, "count": len(values) // size, "type": width}
        if form == "f32" and width == "VEC3":
            accessor |= {"min": [min(data[k::3]) for k in range(3)], "max": [max(data[k::3]) for k in range(3)]}
        self.accessors.append(accessor)
        return len(self.accessors) - 1

    def finish(self, **document: Any) -> bytes:
        """The file. `document` holds scenes, nodes, meshes, skins, materials and so on."""
        blob = bytes(self.blob) + b"\0" * (-len(self.blob) % 4)
        document |= {"asset": {"version": "2.0"}, "accessors": self.accessors, "bufferViews": self.views}
        document["buffers"] = [{"byteLength": len(blob)}]
        return glb_file(document, blob)


def glb_file(document: dict[str, Any], blob: bytes) -> bytes:
    """The two chunks of a glTF binary file. `blob` is padded to four bytes already."""
    text = json_bytes(document, None)
    text += b" " * (-len(text) % 4)
    body = struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(blob), 0x004E4942) + blob
    return struct.pack("<III", 0x46546C67, 2, 12 + len(body)) + body


def glb_parts(data: bytes) -> tuple[dict[str, Any], bytearray]:
    """The document and the binary chunk of a file that `glb_file` wrote."""
    length = struct.unpack_from("<I", data, 12)[0]
    return json.loads(data[20 : 20 + length]), bytearray(data[28 + length :])


def read_png(data: bytes) -> tuple[int, int, bytes]:
    """The width, the height and the RGBA bytes of an image that `png` wrote."""
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR" or data[24:29] != b"\x08\x06\0\0\0":
        raise SourceError("this is no 8 bit RGBA image")
    width, height = struct.unpack_from(">II", data, 16)
    packed, at = b"", 8
    while data[at + 4 : at + 8] != b"IEND":
        size = struct.unpack_from(">I", data, at)[0]
        if data[at + 4 : at + 8] == b"IDAT":
            packed += data[at + 8 : at + 8 + size]
        at += 12 + size
        if at + 8 > len(data):
            raise SourceError("the image is cut short")
    rows = zlib.decompress(packed)
    step = 1 + 4 * width
    if len(rows) != step * height or any(rows[::step]):
        raise SourceError("the rows of the image are packed in a way that this package does not write")
    return width, height, b"".join(rows[step * y + 1 : step * (y + 1)] for y in range(height))


def png(width: int, height: int, rgba: bytes) -> bytes:
    """An 8 bit RGBA image."""
    if width < 1 or height < 1 or len(rgba) != 4 * width * height:
        raise SourceError(f"{len(rgba)} bytes are no image of {width} by {height}")
    rows = b"".join(b"\0" + rgba[4 * width * y : 4 * width * (y + 1)] for y in range(height))
    stored = b"\x78\x01"
    for at in range(0, len(rows), 0xFFFF):
        block = rows[at : at + 0xFFFF]
        stored += struct.pack("<BHH", at + 0xFFFF >= len(rows), len(block), len(block) ^ 0xFFFF) + block
    stored += struct.pack(">I", zlib.adler32(rows))

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    head = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", stored) + chunk(b"IEND", b"")
