"""Nintendo 64 vertices, textures, triangle words and compressed animation tracks. All numbers are big endian.

Two batch layouts exist. In the first one a batch owns its vertices and one 16 bit word for each triangle. In the later one
a mesh owns one vertex block and a batch is a run of commands that load it into a ring of 32 slots.
"""

import struct
from dataclasses import dataclass, field

from core import SourceError
from core.sets import members, plain

SLOTS, REFILL = 32, 16
SYNC, MAX_FRAMES = 123454321, 4096
Face = tuple[int, int, int]


@dataclass(frozen=True)
class Vertex:
    position: tuple[int, int, int]
    st: tuple[int, int]
    normal: tuple[int, int, int]


def vertices(block: bytes, planes: bool) -> list[Vertex]:
    """A block of 16 byte vertices: stride, count, then plain rows or one plane for each byte of the row."""
    stride, count = struct.unpack_from(">II", block, 0)
    if stride != 16 or len(block) != 8 + 16 * count:
        raise SourceError(f"a vertex block of stride {stride} and {count} rows does not fit {len(block)} bytes")
    rows = [block[8 + i :: count] for i in range(count)] if planes else [block[8 + 16 * i :][:16] for i in range(count)]
    out = []
    for row in rows:
        x, y, z, _, s, t, a, b, c = struct.unpack(">3hH2h3bx", row)
        out.append(Vertex((x, y, z), (s, t), (a, b, c)))
    return out


Quat = tuple[float, float, float, float]
Vec = tuple[float, float, float]
Place = tuple[Vec, Quat]  # position and rotation of a joint in the space of its parent


def unit(q: tuple[float, ...]) -> Quat:
    length = sum(v * v for v in q) ** 0.5
    if not length:
        raise SourceError("a rotation has no length")
    x, y, z, w = (v / length for v in q)
    return x, y, z, w


def _rows(block: bytes, stride: int) -> list[bytes]:
    have, count = struct.unpack_from(">II", block, 0)
    if have != stride or len(block) < 8 + stride * count:
        raise SourceError(f"a table of stride {have} is no table of stride {stride}")
    return [block[8 + i * stride : 8 + (i + 1) * stride] for i in range(count)]


def rest_places(block: bytes) -> list[Place]:
    """One row for each joint: offset from the parent as floats and the rotation as signed 16 bit x, y, z, w."""
    out: list[Place] = []
    for row in _rows(block, 20):
        x, y, z, a, b, c, d = struct.unpack(">3f4h", row)
        out.append(((x, y, z), unit((a, b, c, d))))
    return out


def poses(pairs: bytes, rest: bytes, frames: int, positions: "Tracks", rotations: "Tracks") -> list[list[Place]]:
    """Each frame of a clip. `pairs` names the position and rotation track of each joint, 0xffff keeps the rest value."""
    places = rest_places(rest)
    links = [struct.unpack(">HH", row) for row in _rows(pairs, 4)]
    if len(links) != len(places):
        raise SourceError("the track table and the rest table differ in joints")
    out = []
    for frame in range(frames):
        pose: list[Place] = []
        for (at, turn), (moving, turning) in zip(places, links, strict=True):
            if moving != 0xFFFF:
                x, y, z = positions[moving][frame]
                at = (x, y, z)
            if turning != 0xFFFF:
                turn = unit(rotations[turning][frame])
            pose.append((at, turn))
        out.append(pose)
    return out


def rgba5551(word: int) -> bytes:
    wide = [v << 3 | v >> 2 for v in (word >> 11 & 31, word >> 6 & 31, word >> 1 & 31)]
    return bytes([*wide, 255 if word & 1 else 0])


def texture(member: bytes) -> tuple[int, int, list[bytes]]:
    """Width, height and the RGBA frames of one set of the texture bank: header, frames, palettes."""
    head, texels, palettes = (plain(part) for part in members(member))
    kind, width, height = head[0], 1 << head[2], 1 << head[3]
    bits = {0: 8, 1: 4, 3: 4, 4: 16}.get(kind)
    if bits is None:
        raise SourceError(f"texture format {kind} is not known")
    colors: list[bytes] = []
    if bits != 16:
        longest = max(members(palettes), key=len)
        colors = [rgba5551(w) for (w,) in struct.iter_unpack(">H", longest)]
    out = []
    for frame in members(texels):
        data = frame[: width * height * bits // 8]
        if len(data) != width * height * bits // 8:
            raise SourceError("a texture frame is shorter than its size")
        if bits == 16:
            out.append(b"".join(rgba5551(w) for (w,) in struct.iter_unpack(">H", data)))
            continue
        picks = data if bits == 8 else bytes(v for byte in data for v in (byte >> 4, byte & 15))
        if max(picks) >= len(colors):
            raise SourceError("a texel is past its palette")
        out.append(b"".join(colors[v] for v in picks))
    return width, height, out


def _corners(word: int) -> Face:
    return word >> 10 & 31, word >> 5 & 31, word & 31


def ring_faces(words: list[int], count: int) -> list[Face]:
    """First layout. A batch over 32 vertices refills the ring with the next 16 after each word with bit 15."""
    slots = [i if i < count else -1 for i in range(SLOTS)]
    loaded, faces = min(SLOTS, count), []
    for word in words:
        a, b, c = (slots[i] for i in _corners(word))
        if min(a, b, c) < 0:
            raise SourceError("a triangle names an empty slot")
        if not a == b == c:
            faces.append((a, b, c))
        if word & 0x8000:
            for i in range(loaded, min(loaded + REFILL, count)):
                slots[i % SLOTS] = i
            loaded = min(loaded + REFILL, count)
    if loaded != count:
        raise SourceError(f"the words load {loaded} of {count} vertices")
    return faces


@dataclass
class Window:
    """Later layout. The slot ring lives across the batches of one mesh."""

    count: int
    slots: list[int] = field(default_factory=lambda: [-1] * SLOTS)
    cursor: int = 0
    joint: int = 0
    joints: dict[int, int] = field(default_factory=dict)  # vertex to joint
    copies: list[tuple[int, int, int]] = field(default_factory=list)  # vertex, s, t; numbered after the block

    def faces(self, body: bytes) -> list[Face]:
        """Runs the commands of one batch: a triangle, a vertex load, a joint, or new texture coordinates for a slot."""
        out: list[Face] = []
        at = 0
        while at + 2 <= len(body):
            word = body[at] << 8 | body[at + 1]
            top = word >> 8
            if not word:
                break
            if word & 0x8000:
                a, b, c = (self.slots[i] for i in _corners(word))
                if min(a, b, c) < 0:
                    raise SourceError("a triangle names an empty slot")
                out.append((a, b, c))
                at += 2
            elif top >> 4 == 2:
                count, first = word & 31 or SLOTS, word >> 5 & 127
                if first + count > SLOTS or self.cursor + count > self.count:
                    raise SourceError("a vertex load leaves the ring or the block")
                for i in range(count):
                    self.slots[first + i] = self.cursor
                    self.joints[self.cursor] = self.joint
                    self.cursor += 1
                at += 2
            elif top == 0x40:
                self.joint = word & 255
                at += 2
            elif 0x60 <= top <= 0x7F and at + 5 <= len(body) and self.slots[top & 31] >= 0:
                s, t = struct.unpack_from(">hh", body, at + 1)
                old = self.slots[top & 31]
                source = old if old < self.count else self.copies[old - self.count][0]
                self.slots[top & 31] = self.count + len(self.copies)
                self.copies.append((source, s, t))
                at += 5
            else:
                raise SourceError(f"batch command {word:#06x} is not known")
        if any(body[at:]):
            raise SourceError("bytes follow the end of a batch")
        return out


@dataclass(frozen=True)
class Corner:
    joint: int
    position: Vec  # whole numbers as stored, any number once a rest pose moved them
    normal: Vec
    uv: tuple[float, float]  # texels


@dataclass(frozen=True)
class Batch:
    texture: int | None
    colour: tuple[int, int, int, int]
    mirror: bool  # the texture is half of the picture and repeats mirrored along s
    corners: list[Corner]
    faces: list[Face]


WHITE, NO_TEXTURE, MIRROR = (255, 255, 255, 255), 0xFFFFFFFF, 0x800


def texels(st: tuple[int, int], scale: int) -> tuple[float, float]:
    """Texel coordinates of a vertex: s and t over 32, times the two halves of the scale word over 65536."""
    return st[0] / 32 * (scale >> 16) / 65536, st[1] / 32 * (scale & 0xFFFF) / 65536


def later_batches(
    block: list[Vertex], commands: list[bytes], flag_word: int, colour_word: int | None = None
) -> list[Batch]:
    """The batches of one mesh of the later layout. Each member of `commands` is a set of a 24 byte header and a body.

    New coordinates that a command gives to a slot hold the texture scale already. `colour_word` names the header word that
    holds the colour of a batch without a texture. Without it such a batch is refused.
    """
    window, out = Window(len(block)), []
    for member in commands:
        head, body = (plain(part) for part in members(member))
        words = struct.unpack(">6I", head)
        faces = window.faces(body)
        if not faces:
            continue
        texture, colour = None if words[0] == NO_TEXTURE else words[0], WHITE
        if texture is None:
            if colour_word is None:
                raise SourceError("a batch without a texture has no known colour")
            r, g, b, a = struct.pack(">I", words[colour_word])
            colour = (r, g, b, a)
        used = sorted({i for face in faces for i in face})
        corners = []
        for i in used:
            if i < window.count:
                source, uv = i, texels(block[i].st, words[5])
            else:
                source, s, t = window.copies[i - window.count]
                uv = (s / 32, t / 32)
            corners.append(Corner(window.joints[source], block[source].position, block[source].normal, uv))
        local = {i: n for n, i in enumerate(used)}
        mirror = bool(words[flag_word] & MIRROR)
        out.append(Batch(texture, colour, mirror, corners, [(local[a], local[b], local[c]) for a, b, c in faces]))
    if window.cursor != window.count:
        raise SourceError(f"the batches load {window.cursor} of {window.count} vertices")
    return out


class Bits:
    """Reads numbers low bit first."""

    def __init__(self, data: bytes, at: int = 0) -> None:
        self.value, self.size, self.at = int.from_bytes(data, "little"), 8 * len(data), at

    def read(self, width: int) -> int:
        if self.at + width > self.size:
            raise SourceError("an animation stream ends early")
        value = self.value >> self.at & (1 << width) - 1
        self.at += width
        return value


def _float(word: int) -> float:
    value: float = struct.unpack(">f", struct.pack(">I", word))[0]
    return value


def _channel(bits: Bits, encoding: int, frames: int, rotation: bool) -> list[float]:
    if bits.read(31) != SYNC:
        raise SourceError("an animation channel has no sync word")
    if encoding == 2:
        return [_float(bits.read(32)) for _ in range(frames)]
    segments = bits.read(6) if encoding == 0 else 0
    if rotation:
        low, high = (-1 + 2 * bits.read(6) / 63 for _ in range(2))
    else:
        low, high = (_float(bits.read(32)) for _ in range(2))
    width = bits.read(6)
    full = (1 << width) - 1
    if encoding == 1:
        return [low + (bits.read(width) / full if full else 0.5) * (high - low) for _ in range(frames)]
    out: list[float] = []
    for _ in range(segments):
        span = bits.read(6)
        p0, p1, p2, p3 = (bits.read(width) for _ in range(4))
        if not width:
            out += [(low + high) / 2] * span
            continue
        scale, step = (high - low) / full, 1 / (span - 1) if span >= 2 else 1.0
        c1 = (32 * p1 - 21 * p0 - 12 * p2 + p3) / 3 * scale * step
        c2 = (14 * p0 - 32 * p1 + 20 * p2 - 2 * p3) * scale * step**2
        c3 = (64 * p1 - 24 * p0 - 48 * p2 + 8 * p3) / 3 * scale * step**3
        out += [p0 * scale + low + c1 * t + c2 * t * t + c3 * t**3 for t in range(span)]
    if len(out) != frames:
        raise SourceError(f"the segments of a channel cover {len(out)} of {frames} frames")
    return out


Tracks = list[list[tuple[float, ...]]]  # track, frame, numbers


def cubic_tracks(streams: bytes) -> tuple[int, Tracks, Tracks]:
    """Later layout: frames, position tracks and rotation tracks of one set of header, positions and rotations."""
    header, positions, rotations = (plain(part) for part in members(streams))
    _, frames, encoding, _, turning, moving = struct.unpack_from(">iiifii", header, 0)
    if not 0 < frames <= MAX_FRAMES or encoding not in (0, 1, 2) or min(turning, moving) < 0:
        raise SourceError("an animation header is out of range")
    out: list[Tracks] = []
    for data, tracks, channels in ((positions, moving, 3), (rotations, turning, 4)):
        words = struct.unpack(f">{len(data) // 4}I", data)
        bits = Bits(struct.pack(f"<{len(words)}I", *words))
        found = [[_channel(bits, encoding, frames, channels == 4) for _ in range(channels)] for _ in range(tracks)]
        out.append([list(zip(*track, strict=True)) for track in found])
    return frames, out[0], out[1]
