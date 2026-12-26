"""Puts painted lights on chosen walls of a level that is baked: a grate, a vent with lit gaps. It names no game.

A painted light takes the place of one tile of a texture on one wall. It adds no geometry and changes no file of the level. Its
picture holds only pixels of ours: where the alpha is 0, the tile of the level shows. The game reads the list for the light that
we paint and never for the light of the original.

The author names a kit and a place on a wall. This module finds the piece, the run of its triangles that make the wall, and the
tile. The form is motech.painted-light/1.
"""

import hashlib
import math
from collections.abc import Sequence
from typing import Any

from core import SourceError
from core.files import json_bytes, png, read_png
from core.light_files import Piece
from core.light_scene import Vec
from core.rays import Face, across, unit

FORM = "motech.painted-light/1"
MOST = 32  # painted lights of one level
SIDE = 1024  # texels
NEAR = 0.05  # metres that a place may lie off its wall
FLAT = 0.999  # the cosine between two triangles of one wall


def pictures(kit: dict[str, Any]) -> tuple[bytes, bytes]:
    """The paint and the glow of a kit as PNG files. A kit is text, so that a reader sees that its pixels are ours: `inks` gives
    each sign a colour, `paint` holds a row of signs for each row of the tile, and a dot leaves the tile as it is. `glow` holds
    two hex digits for each texel, or two dots for none."""
    if set(kit) != {"about", "inks", "paint", "glow"}:
        raise SourceError("a kit holds about, inks, paint and glow")
    inks, rows, light = kit["inks"], kit["paint"], kit["glow"]
    wide, high = len(rows[0]), len(rows)
    if len(light) != high or any(len(row) != wide for row in rows) or any(len(row) != 2 * wide for row in light):
        raise SourceError("the rows of a kit have one length, and its glow has as many")
    if lost := sorted(set("".join(rows)) - set(inks) - {"."}):
        raise SourceError(f"a kit has no ink {lost[0]}")
    paint = b"".join(bytes((*inks[sign], 255)) if sign != "." else bytes(4) for row in rows for sign in row)
    glow = bytes.fromhex("".join(light).replace(".", "0"))
    return png(wide, high, paint), png(wide, high, b"".join(bytes((v, v, v, 255)) for v in glow))


def _share(face: Face, at: Vec) -> tuple[float, tuple[float, float, float]] | None:
    """How far a place lies off the plane of a triangle, and the weights of its corners there, or None beside the triangle."""
    a, b, c = face.corners
    normal = across(a, b, c)
    size = sum(v * v for v in normal)
    if not size:
        return None
    off = sum((p - q) * n for p, q, n in zip(at, a, normal, strict=True)) / size ** 0.5
    weights = []
    for p, q in ((b, c), (c, a), (a, b)):
        part = across(p, q, at)
        weights.append(sum(x * n for x, n in zip(part, normal, strict=True)) / size)
    if min(weights) < -1e-6:
        return None
    return abs(off), (weights[0], weights[1], weights[2])


def spot(faces: Sequence[Face], at: Vec) -> tuple[int, tuple[int, int]]:
    """The triangle that a place lies on, and the tile of its texture there."""
    best: tuple[float, int, tuple[float, float, float]] | None = None
    for number, face in enumerate(faces):
        found = _share(face, at)
        if found and found[0] <= NEAR and (best is None or found[0] < best[0]):
            best = found[0], number, found[1]
    if best is None:
        raise SourceError(f"no wall is at {list(at)}")
    _, number, weights = best
    u, v = (sum(w * corner[k] for w, corner in zip(weights, faces[number].coordinates, strict=True)) for k in (0, 1))
    return number, (math.floor(u), math.floor(v))


def wall(faces: Sequence[Face], number: int) -> tuple[int, int]:
    """The run of triangles round one that make its wall: one plane, one piece and one texture. The first and the count."""
    face = faces[number]
    normal = unit(across(*face.corners))

    def same(k: int) -> bool:
        other = faces[k]
        if (other.instance, other.material) != (face.instance, face.material):
            return False
        a = other.corners[0]
        off = sum((p - q) * n for p, q, n in zip(a, face.corners[0], normal, strict=True))
        facing = sum(p * q for p, q in zip(unit(across(*other.corners)), normal, strict=True))
        return facing > FLAT and abs(off) < NEAR

    first = last = number
    while first and same(first - 1):
        first -= 1
    while last + 1 < len(faces) and same(last + 1):
        last += 1
    return first, last + 1 - first


def document(level: str, profile: bytes, faces: Sequence[Face], pieces: Sequence[Piece], places: Sequence[dict[str, Any]],
             kits: dict[str, tuple[bytes, bytes]], texture: str) -> dict[str, bytes]:
    """The pictures by their path, and under the empty path the list. `kits` holds the paint and the glow of each kit."""
    if not 0 < len(places) <= MOST:
        raise SourceError(f"{level}: a level has 1 to {MOST} painted lights and not {len(places)}")
    files, paints, taken = dict[str, bytes](), [], dict[int, str]()
    starts, count = [], 0
    for piece in pieces:
        starts.append(count // 3)
        count += piece.corners
    if count != 3 * len(faces):
        raise SourceError(f"{level}: the pieces hold {count} corners and the scene {3 * len(faces)}")
    for place in places:
        name = place["kit"]
        if name not in kits:
            raise SourceError(f"{level}: there is no kit {name}")
        sizes = [read_png(picture)[:2] for picture in kits[name]]
        if sizes[0] != sizes[1] or max(sizes[0]) > SIDE:
            raise SourceError(f"{name}: the paint and the glow have one size of at most {SIDE} texels a side")
        if min(place["color"]) < 0 or not 0 < max(place["color"]) <= 1 or not 0 < place["intensity"] <= 1:
            raise SourceError(f"{level}: {name} at {place['at']} needs a colour and an intensity up to 1, and not black")
        x, y, z = place["at"]
        number, tile = spot(faces, (x, y, z))
        first, many = wall(faces, number)
        for each in range(first, first + many):
            if each in taken:
                raise SourceError(f"{level}: {name} at {place['at']} lies on the wall that {taken[each]} has")
            taken[each] = f"{name} at {place['at']}"
        index = max(k for k, start in enumerate(starts) if start <= number)
        piece, path = pieces[index], f"{texture}_{name.rpartition('/')[2]}"
        for ending, picture in zip(("", "_glow"), kits[name], strict=True):
            if files.setdefault(f"{path}{ending}.png", picture) != picture:
                raise SourceError(f"{level}: two kits are called {name.rpartition('/')[2]}")
        paints.append({"piece": {"sector": piece.sector, "prop": piece.prop, "object": piece.object, "variant": piece.variant},
                       "indices": [3 * (first - starts[index]), 3 * many], "tile": list(tile), "paint": f"{path}.png",
                       "glow": f"{path}_glow.png", "color": place["color"], "intensity": place["intensity"]})
    files[""] = json_bytes({"schema": FORM, "level": level, "profile": hashlib.sha256(profile).hexdigest(), "paints": paints})
    return files
