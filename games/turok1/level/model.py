"""Triangle batches of one scenery object and the frames of one texture set."""

import struct
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.files import png
from games.turok1.level.rom import OBJECTS, TEXTURES, Cart, kids

SLOTS, REFILL = 32, 16
NO_TEXTURE = 0xFFFFFFFF
GREY = 3  # the texture format whose palette holds pairs of grey and alpha

Tint = tuple[int, int]  # the colour of white, then of black, each as red, green, blue and alpha in one word


def ring_faces(words: tuple[int, ...], vertices: int) -> list[tuple[int, int, int]]:
    """The faces of a batch. The 32 slots hold the first 32 vertices. A word with bit 15 closes a group, and the next
    16 vertices then replace the oldest slots. A word of one repeated slot draws nothing."""
    refills = (max(vertices - SLOTS, 0) + REFILL - 1) // REFILL
    if not words or not words[-1] & 0x8000 or sum(w >> 15 for w in words) != 1 + refills:
        raise SourceError(f"the words of a batch do not close {1 + refills} groups for {vertices} vertices")
    loaded = min(SLOTS, vertices)
    slots = [i if i < loaded else -1 for i in range(SLOTS)]
    faces = []
    for word in words:
        face = (slots[word >> 10 & 31], slots[word >> 5 & 31], slots[word & 31])
        if min(face) < 0:
            raise SourceError("a triangle names an empty vertex slot")
        if len(set(face)) > 1:
            faces.append(face)
        if word & 0x8000:
            for vertex in range(loaded, min(loaded + REFILL, vertices)):
                slots[vertex % SLOTS] = vertex
            loaded = min(loaded + REFILL, vertices)
    return faces


@dataclass(frozen=True)
class Batch:
    texture: int
    flags: int
    scale: tuple[float, float]  # texels for one unit of the stored coordinates, before the image size
    positions: list[tuple[int, int, int]]
    texcoords: list[tuple[int, int]]
    normals: list[tuple[float, float, float]]
    faces: list[tuple[int, int, int]]
    tint: Tint


def read_batch(raw: bytes) -> Batch:
    head_raw, words_raw, block = kids(raw)
    head = struct.unpack(">6I", head_raw)
    stride, count = struct.unpack_from(">II", words_raw)
    size, vertices = struct.unpack_from(">II", block)
    if stride != 2 or size != 16 or len(block) != 8 + 16 * vertices or len(words_raw) < 8 + 2 * count:
        raise SourceError("a batch holds no word leaf and vertex block")
    planes = [block[8 + k * vertices : 8 + (k + 1) * vertices] for k in range(16)]
    halves = [
        struct.unpack(f">{vertices}h", bytes(b for pair in zip(planes[k], planes[k + 1], strict=True) for b in pair))
        for k in (0, 2, 4, 8, 10)
    ]
    normals = []
    for signed in zip(*(struct.unpack(f">{vertices}b", planes[k]) for k in (12, 13, 14)), strict=True):
        length = sum(c * c for c in signed) ** 0.5
        if abs(length - 127) >= 6:
            raise SourceError("a vertex holds no unit normal")
        normals.append((signed[0] / length, signed[1] / length, signed[2] / length))
    return Batch(
        head[0], head[1], ((head[4] >> 16) / 65536 / 32, (head[4] & 0xFFFF) / 65536 / 32),
        list(zip(*halves[:3], strict=True)), list(zip(*halves[3:], strict=True)), normals,
        ring_faces(struct.unpack_from(f">{count}H", words_raw, 8), vertices), (head[2], head[3]),
    )


def read_object(cart: Cart, index: int) -> tuple[list[Batch], dict[str, Any]]:
    """The batches of the finest detail level of a scenery object, which has one node. An object may draw nothing."""
    raw, row = cart.member(OBJECTS, index)
    nodes = kids(kids(kids(raw)[1])[1])
    if len(nodes) != 1:
        raise SourceError(f"object {index} has {len(nodes)} nodes and is no scenery")
    details = kids(kids(nodes[0])[2])
    batches = [read_batch(b) for b in kids(details[0])] if details else []
    return [b for b in batches if b.faces], row


def rgba(word: int) -> bytes:
    r, g, b = word >> 11 & 31, word >> 6 & 31, word >> 1 & 31
    return bytes((r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2, 255 * (word & 1)))


def tinted(pair: int, tint: Tint) -> bytes:
    """A grey and alpha pair as the chip draws it: black takes the second tint and white the first. A pair of equal tints
    draws one colour, and only then the alpha is the picture. The game blends the others, and a pack has no blending."""
    grey, light, dark = pair >> 8, tint[0].to_bytes(4, "big"), tint[1].to_bytes(4, "big")
    colour = bytes(round(d + (a - d) * grey / 255) for a, d in zip(light[:3], dark[:3], strict=True))
    return colour + bytes([pair & 0xFF if light[:3] == dark[:3] else 255])


@dataclass(frozen=True)
class Texture:
    width: int
    height: int
    images: list[bytes]  # PNG files
    kind: str  # "frames" of an animation, or colour "variations" of one frame
    cutout: bool
    source: dict[str, Any]


def is_grey(cart: Cart, index: int) -> bool:
    return kids(cart.member(TEXTURES, index)[0])[0][0] == GREY


def read_texture(cart: Cart, index: int, tint: Tint | None = None) -> Texture:
    raw, row = cart.member(TEXTURES, index)
    return decode_texture(raw, row, str(index), tint)


def decode_texture(raw: bytes, row: dict[str, Any], name: str, tint: Tint | None = None) -> Texture:
    """A header (format, variant, log width, log height), a set of frames and a set of palettes. A set with one palette
    for each frame pairs them, a set with one palette shares it, and one frame with several palettes is one image for
    each variation. Format 4 stores colours with no palette, and format 3 needs the tints of the batch."""
    head, texels, palettes_raw = kids(raw)
    kind, width, height = head[0], 1 << head[2], 1 << head[3]
    bits = {0: 8, 1: 4, 3: 4, 4: 16}.get(kind)
    if bits is None:
        raise SourceError(f"texture {name} has the unknown format {kind}")
    if (kind == GREY) != (tint is not None):
        raise SourceError(f"texture {name} of format {kind} was read {'with' if tint else 'without'} tints")
    frames = kids(texels)
    palettes = [] if bits == 16 else kids(palettes_raw)
    variations = len(frames) == 1 and len(palettes) > 1
    if bits != 16 and not variations and len(palettes) not in (1, len(frames)):
        raise SourceError(f"texture {name}: {len(palettes)} palettes for {len(frames)} frames")
    images, cutout = [], False
    for number in range(max(len(frames), len(palettes) if variations else 0)):
        data = frames[min(number, len(frames) - 1)][: width * height * bits // 8]  # format 4 also holds smaller levels
        if len(data) != width * height * bits // 8:
            raise SourceError(f"texture {name}: frame {number} is too short")
        if bits == 16:
            colors = [rgba(w) for w in struct.unpack(f">{width * height}H", data)]
        else:
            palette_raw = palettes[min(number, len(palettes) - 1)]
            words = struct.unpack(f">{len(palette_raw) // 2}H", palette_raw)
            palette = [tinted(w, tint) if tint else rgba(w) for w in words]
            picks = data if bits == 8 else bytes(n for b in data for n in (b >> 4, b & 15))
            if max(picks) >= len(palette):
                raise SourceError(f"texture {name}: a pixel is outside its palette")
            colors = [palette[p] for p in picks]
        cutout = cutout or any(c[3] < 255 for c in colors)
        images.append(png(width, height, b"".join(colors)))
    if not images:
        raise SourceError(f"texture {name} has no frame")
    return Texture(width, height, images, "variations" if variations else "frames", cutout, row)
