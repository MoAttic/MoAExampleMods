"""Reads the RenderWare files of the disc: VER2 archives, skinned DFF clumps and PS2 texture dictionaries.

The body parts of the player hold plain geometry. A clump whose geometry is native to the PS2 is refused. Every number
of a clump stays as stored: metres, z up.
"""

import struct
from collections.abc import Iterator
from dataclasses import dataclass

from core import SourceError
from core.disc.iso9660 import Iso
from core.ps2 import gs
from core.ps2.vif import unpack_stream

STRUCT, STRING, EXTENSION, MATERIALS, FRAMES, GEOMETRY, CLUMP = 0x01, 0x02, 0x03, 0x08, 0x0E, 0x0F, 0x10
TEXTURE, DICTIONARY, GEOMETRIES, SKIN, HANIM, NAME = 0x15, 0x16, 0x1A, 0x116, 0x11E, 0x0253F2FE
BIN_MESH, NATIVE_DATA, PLATFORM = 0x50E, 0x510, 4
CNT, REF, RET = 1, 3, 6  # the DMA tags of native geometry
NATIVE, PRELIT, TEXTURED, TEXTURED2, NORMALS = 0x01000000, 0x08, 0x04, 0x80, 0x10
PAL8, SWIZZLED = 0x2000, 0x20000
GIF_HEAD = 80  # the register writes and the image tag in front of each block of a PS2 texture
SECTOR = 2048

Vec = tuple[float, float, float]


@dataclass(frozen=True)
class Bone:
    id: int
    name: str
    parent: int  # the number of a lower bone, -1 for the root
    inverse: tuple[float, ...]  # 16 floats: model space to bone space, rows right, up, at and position


@dataclass(frozen=True)
class Mesh:
    name: str  # of the first frame, such as the body build
    positions: list[Vec]
    normals: list[Vec]
    uvs: list[tuple[float, float]]
    faces: list[tuple[int, int, int]]
    joints: list[int]  # the bone with the most weight, one for each vertex
    bones: list[Bone]


def archive(iso: Iso, path: str) -> dict[str, tuple[int, int]]:
    """The lower case name of each entry of a VER2 archive, with its byte range in the archive."""
    magic, count = struct.unpack("<4sI", iso.read(path, 0, 8))
    if magic != b"VER2":
        raise SourceError(f"{path} is no VER2 archive")
    table = iso.read(path, 8, 8 + 32 * count)
    out = {}
    for offset, streaming, stored, name in struct.iter_unpack("<IHH24s", table):
        start = offset * SECTOR
        out[name.split(b"\0")[0].decode("ascii").lower()] = (start, start + (stored or streaming) * SECTOR)
    return out


def chunks(data: bytes) -> Iterator[tuple[int, bytes]]:
    """The kind and body of each chunk. Zeros after the last one are the padding of the archive."""
    at = 0
    while at + 12 <= len(data):
        kind, size = struct.unpack_from("<II", data, at)
        if not kind and not size:
            return
        if at + 12 + size > len(data):
            raise SourceError(f"chunk {kind:#x} ends past its parent")
        yield kind, data[at + 12 : at + 12 + size]
        at += 12 + size


def children(data: bytes, kind: int) -> list[bytes]:
    return [body for found, body in chunks(data) if found == kind]


def child(data: bytes, kind: int) -> bytes:
    found = children(data, kind)
    if not found:
        raise SourceError(f"no chunk {kind:#x}")
    return found[0]


def _frames(data: bytes) -> tuple[list[int], list[str], dict[int, int], list[int]]:
    """Parent and name of each frame, the frame of each bone id and the bone ids in the order of the hierarchy."""
    info = child(data, STRUCT)
    count = struct.unpack_from("<I", info)[0]
    parents = [struct.unpack_from("<i", info, 4 + 56 * i + 48)[0] for i in range(count)]
    names, ids, order = [], {}, []
    for number, plugins in enumerate(children(data, EXTENSION)):
        found = children(plugins, NAME)
        names.append(found[0].split(b"\0")[0].decode("ascii").strip() if found else "")
        for anim in children(plugins, HANIM):
            _, bone, nodes = struct.unpack_from("<III", anim)
            ids[bone] = number
            if nodes:  # the root of the hierarchy also lists every node: id, index, flags
                order = [struct.unpack_from("<I", anim, 20 + 12 * i)[0] for i in range(nodes)]
    if len(names) != count or not order or any(bone not in ids for bone in order):
        raise SourceError("the frames do not give a bone hierarchy")
    return parents, names, ids, order


@dataclass(frozen=True)
class _Surface:
    positions: list[Vec]
    normals: list[Vec]
    uvs: list[tuple[float, float]]
    faces: list[tuple[int, int, int]]
    joints: list[int]


def _plain(info: bytes, skin: bytes) -> tuple[_Surface, int]:
    """A geometry in the plain form, and the offset of the bind matrices in its skin."""
    _, count, vertices, _ = struct.unpack_from("<IIII", info)
    if len(info) != 40 + 32 * vertices + 8 * count:
        raise SourceError("the geometry does not have the size of its counts")
    uvs = [(u, v) for u, v in struct.iter_unpack("<2f", info[16 : 16 + 8 * vertices])]
    at = 16 + 8 * vertices
    faces = [(a, b, c) for b, a, _, c in struct.iter_unpack("<4H", info[at : at + 8 * count])]
    at += 8 * count + 24  # the bounding sphere and two flags
    points = list(struct.iter_unpack("<3f", info[at : at + 24 * vertices]))
    start = 4 + skin[1]
    picks = skin[start : start + 4 * vertices]
    weights = struct.unpack_from(f"<{4 * vertices}f", skin, start + 4 * vertices)
    joints = [picks[4 * v + max(range(4), key=lambda k: weights[4 * v + k])] for v in range(vertices)]
    surface = _Surface(
        [(p[0], p[1], p[2]) for p in points[:vertices]], [(p[0], p[1], p[2]) for p in points[vertices:]], uvs, faces, joints,
    )
    return surface, start + 20 * vertices


def _stream(chain: bytes) -> bytes:
    """The VIF stream of a DMA chain. Each tag brings two VIF codes of its own; `ref` points back into the chain."""
    out, at = bytearray(), 0
    while at + 16 <= len(chain):
        word, address = struct.unpack_from("<II", chain, at)
        size, kind = 16 * (word & 0xFFFF), word >> 28 & 7
        out += chain[at + 8 : at + 16]
        start = 16 * address if kind == REF else at + 16
        if kind not in (CNT, REF, RET) or start + size > len(chain):
            raise SourceError(f"a DMA tag of the kind {kind} at {at:#x} is not read here")
        out += chain[start : start + size]
        at += 16 if kind == REF else 16 + size
        if kind == RET:
            return bytes(out)
    raise SourceError("the DMA chain has no end")


def _strips(native: bytes, meshes: int) -> _Surface:
    """The batches of the PS2 form. Each batch unpacks places, texture places, normals and weights, and is one strip.

    A place is three numbers over 1024, a texture place two over 4096, a normal three over 127. The fourth number of a
    place is -32768 where no triangle ends. A weight is a float whose low bits hold the bone number plus one.
    """
    if struct.unpack_from("<I", native, 12)[0] != PLATFORM:
        raise SourceError("the native geometry is not of the PS2")
    out = _Surface([], [], [], [], [])
    at = 16
    for _ in range(meshes):
        size = struct.unpack_from("<I", native, at)[0]
        unpacks = unpack_stream(_stream(native[at + 8 : at + 8 + size]))
        at += 8 + size
        if len(unpacks) % 4 or [u.address for u in unpacks] != [0, 1, 2, 3] * (len(unpacks) // 4):
            raise SourceError("a batch does not hold places, texture places, normals and weights")
        for n in range(0, len(unpacks), 4):
            places, uvs, normals, weights = (unpack.rows for unpack in unpacks[n : n + 4])
            base = len(out.positions)
            if len(weights) > min(len(places), len(uvs), len(normals)):
                raise SourceError("a batch holds more weights than vertices")
            for i, row in enumerate(places[: len(weights)]):  # the rows past the weights only fill the last quadword
                x, y, z, w = (value or 0 for value in row)
                out.positions.append((x / 1024, y / 1024, z / 1024))
                u, v = (value or 0 for value in uvs[i][:2])
                out.uvs.append((u / 4096, v / 4096))
                nx, ny, nz = (value or 0 for value in normals[i][:3])
                out.normals.append((nx / 127, ny / 127, nz / 127))
                out.joints.append(_bone(weights[i]))
                if i >= 2 and w != -32768:
                    a, b, c = base + i - 2, base + i - 1, base + i
                    face = (b, a, c) if i % 2 else (a, b, c)
                    if len({out.positions[k] for k in face}) == 3:
                        out.faces.append(face)
    return out


def _bone(weights: tuple[int | None, ...]) -> int:
    words = [w or 0 for w in weights]
    best = max(words, key=lambda w: struct.unpack("<f", struct.pack("<I", w & 0xFFFFFC00))[0])
    if not best & 0x3FF:
        raise SourceError("a vertex follows no bone")
    return ((best & 0x3FF) >> 2) - 1


def _mesh(clump: bytes) -> Mesh:
    parents, names, ids, order = _frames(child(clump, FRAMES))
    geometry = child(child(clump, GEOMETRIES), GEOMETRY)
    info = child(geometry, STRUCT)
    flags, _, _, morphs = struct.unpack_from("<IIII", info)
    if flags & (PRELIT | TEXTURED2) or flags & (TEXTURED | NORMALS) != TEXTURED | NORMALS or morphs != 1:
        raise SourceError(f"geometry flags {flags:#x} do not give one texture and normals")
    extension = child(geometry, EXTENSION)
    if flags & NATIVE:
        skin = child(child(extension, SKIN), STRUCT)
        if struct.unpack_from("<I", skin)[0] != PLATFORM:
            raise SourceError("the native skin is not of the PS2")
        skin = skin[4:]
        meshes = struct.unpack_from("<I", child(extension, BIN_MESH), 4)[0]
        surface, at = _strips(child(extension, NATIVE_DATA), meshes), 4 + skin[1]
    else:
        skin = child(extension, SKIN)
        surface, at = _plain(info, skin)
    if skin[0] != len(order) or max(surface.joints) >= len(order):
        raise SourceError(f"the skin has {skin[0]} bones and the hierarchy {len(order)}")
    frame_bone = {ids[bone]: number for number, bone in enumerate(order)}
    out = []
    for number, bone in enumerate(order):
        above = parents[ids[bone]]
        while above >= 0 and above not in frame_bone:
            above = parents[above]
        parent = frame_bone.get(above, -1)
        if parent >= number:
            raise SourceError("a bone comes before its parent")
        matrix = struct.unpack_from("<16f", skin, at + 64 * number)
        out.append(Bone(bone, names[ids[bone]], parent, matrix))
    name = next((n for n in names if n), "")
    return Mesh(name, surface.positions, surface.normals, surface.uvs, surface.faces, surface.joints, out)


def mesh(data: bytes, build: str | None = None) -> Mesh:
    """The clump of a DFF file. A body part of the player has one clump for each build, named by its root bone."""
    found = [_mesh(clump) for clump in children(data, CLUMP)]
    if build is not None:
        found = [m for m in found if m.name == build]
    if len(found) != 1:
        raise SourceError(f"{len(found)} clumps of the build {build}, and one is wanted")
    return found[0]


def texture(body: bytes) -> tuple[str, int, int, bytes]:
    """Name, width, height and RGBA8 pixels of the largest level of one PS2 texture."""
    parts = list(chunks(body))
    if len(parts) < 4 or not parts[0][1].startswith(b"PS2\0"):
        raise SourceError("the texture is not native to the PS2")
    name = parts[1][1].split(b"\0")[0].decode("ascii")
    info, blocks = [b for _, b in chunks(parts[3][1])][:2]
    width, height, depth, form = struct.unpack_from("<IIII", info)
    pixels, clut = struct.unpack_from("<II", info, 48)
    if depth != 8 or not form & PAL8 or len(blocks) < pixels + clut or clut != GIF_HEAD + 1024:
        raise SourceError(f"{name}: no 8 bit texture with a palette of 256 colours")
    sent_width, sent_height = struct.unpack_from("<II", blocks, 32)  # the TRXREG write of the first level
    data = blocks[GIF_HEAD : GIF_HEAD + 4 * sent_width * sent_height if form & SWIZZLED else GIF_HEAD + width * height]
    indices = gs.unswizzle(data, width, height, 8, sent_width, sent_height) if form & SWIZZLED else data
    colors = gs.palette(blocks[pixels + GIF_HEAD : pixels + clut], 256)
    return name, width, height, b"".join(colors[i] for i in indices)


def textures(data: bytes) -> dict[str, tuple[int, int, bytes]]:
    """Every texture of a dictionary under its name."""
    out = {}
    for body in children(child(data, DICTIONARY), TEXTURE):
        name, width, height, rgba = texture(body)
        out[name] = (width, height, rgba)
    return out
