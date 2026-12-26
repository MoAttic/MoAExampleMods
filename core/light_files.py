"""Writes the baked light of a level in the form motech.baked-light/1. It names no game.

The form is agreed with the game that reads it. The images hold the square root of linear light over the scale of the image.
A corner of a triangle is named by its piece and its place in the index list of the model that the piece draws, so the game
needs no new model file. The profile of the level goes along byte for byte.
"""

import hashlib
import struct
from collections.abc import Sequence
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.files import json_bytes, png
from core.light_air import Air
from core.light_layers import CHANNELS, Layers
from core.raybake import WIDTH, Rgb

IMAGES = ("lamps", "sky", "bounce")
WHOLE_LEVEL = 0xFFFFFFFF  # the sector of a piece that is a node of level.glb


@dataclass(frozen=True)
class Piece:
    """One drawn piece, in the order of the light scene. `turned` says that its faces run the other way there."""

    sector: int
    prop: int
    object: int
    variant: int
    corners: int
    turned: bool


def _stored(value: float, scale: float) -> int:
    return min(255, int(255 * (value / scale) ** 0.5 + 0.5))


def image(layers: Layers, part: str) -> tuple[bytes, float]:
    """A part as a PNG, and its scale."""
    light = layers.parts[part]
    scale = max(max(light), 1e-6)
    pixels = bytearray(b"\xff" * (4 * WIDTH * layers.height))
    for k in range(3):
        pixels[k::4] = bytes(_stored(v, scale) for v in light[k::3])
    return png(WIDTH, layers.height, bytes(pixels)), scale


def visibility(layers: Layers, chosen: dict[str, str]) -> bytes:
    """The visibility of all suns and live lamps in one PNG. Lights of one channel never reach the same texel."""
    pixels = bytearray(4 * WIDTH * layers.height)
    for name, channel in chosen.items():
        k = CHANNELS.index(channel)
        for texel, share in enumerate(layers.visibility[name]):
            if share:
                pixels[4 * texel + k] = int(255 * share + 0.5)
    return png(WIDTH, layers.height, bytes(pixels))


def corners(pieces: Sequence[Piece], data: bytes) -> bytes:
    """`baked_light.bin`. `data` is what the bake gives: a header of twelve bytes, then two floats for each corner."""
    count = struct.unpack_from("<I", data, 8)[0]
    if sum(piece.corners for piece in pieces) != count or any(piece.corners % 3 for piece in pieces):
        raise SourceError(f"the pieces hold {sum(piece.corners for piece in pieces)} corners and the bake {count}")
    table, out, first = bytearray(), bytearray(), 0
    for piece in pieces:
        table += struct.pack("<6I", piece.sector, piece.prop, piece.object, piece.variant, first, piece.corners)
        for face in range(first, first + piece.corners, 3):
            for corner in ((0, 2, 1) if piece.turned else (0, 1, 2)):
                out += data[12 + 8 * (face + corner) : 20 + 8 * (face + corner)]
        first += piece.corners
    return struct.pack("<4s3I", b"MTBL", 1, len(pieces), count) + bytes(table) + bytes(out)


def probes(air: Air) -> bytes:
    """`light_probes.bin`."""
    held = [probe for probe in air.probes if probe]
    if not held:
        raise SourceError("every probe of the level stands in a wall")
    sky, bounce = (max(max((v for probe in held for rgb in probe[k] for v in rgb), default=0.0), 1e-6) for k in (0, 1))

    def six(values: list[Rgb], scale: float) -> bytes:
        return bytes(_stored(v, scale) for rgb in values for v in rgb)

    head = struct.pack("<4sI3f3f3I2f", b"MTLP", 1, *air.origin, *(air.step,) * 3, *air.count, sky, bounce)
    return head + b"".join(b"\1" + six(p[0], sky) + six(p[1], bounce) if p else bytes(37) for p in air.probes)


def write(base: str, texture: str, level: str, profile: bytes, read: dict[str, bytes], pieces: Sequence[Piece], layers: Layers,
          chosen: dict[str, str], air: Air, exposure: float, density: float, ceiling: float) -> dict[str, bytes]:
    """All files of the baked light by their path. `read` holds each file that the bake read."""
    files = {f"{base}/light_profile.json": profile, f"{base}/baked_light.bin": corners(pieces, layers.corners),
             f"{base}/light_probes.bin": probes(air), f"{texture}_visibility.png": visibility(layers, chosen)}
    parts = {}
    for part in IMAGES:
        files[f"{texture}_{part}.png"], scale = image(layers, part)
        parts[part] = {"image": f"{texture}_{part}.png", "scale": scale}
    document: dict[str, Any] = {
        "schema": "motech.baked-light/1", "level": level,
        "source": {path: hashlib.sha256(data).hexdigest() for path, data in sorted(read.items())},
        "profile": hashlib.sha256(profile).hexdigest(), "width": WIDTH, "height": layers.height, "texels_per_metre": density,
        "corners": f"{base}/baked_light.bin", "probes": f"{base}/light_probes.bin", "parts": parts,
        "visibility": {"image": f"{texture}_visibility.png", "channels": chosen}, "exposure": exposure, "ceiling": ceiling}
    files[f"{base}/baked_light.json"] = json_bytes(document)
    return files
