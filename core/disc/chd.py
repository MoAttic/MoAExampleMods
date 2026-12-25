"""MAME CHD version 5 CD images: the header, the compressed hunk map and the codecs cdlz, cdzl and cdfl.

Every hunk is checked against its CRC in the map. `verify` also proves the whole image against the SHA-1 of the header.
"""

import binascii
import hashlib
import lzma
import struct
import zlib
from collections.abc import Iterator
from functools import lru_cache
from pathlib import Path
from typing import NamedTuple

from core import SourceError
from core.disc.bits import Bits, Huffman
from core.disc.ecc import restore
from core.disc.flac import decode_frames

FRAME, SECTOR, SUBCODE = 2448, 2352, 96
RAW, SELF = 4, 5  # map types; 0 to 3 name one of the codecs of the header
RLE_SMALL, RLE_LARGE, SELF_0, SELF_1 = 7, 8, 9, 10
TRACKS = {"MODE1": (2048, 0), "MODE1_RAW": (SECTOR, 16), "MODE2_RAW": (SECTOR, 24)}  # stored size, start of user data


class Hunk(NamedTuple):
    kind: int
    length: int
    offset: int  # in the file, or the number of the copied hunk for SELF
    crc: int


def read_map(data: bytes, hunks: int, hunk_bytes: int) -> list[Hunk]:
    """The map of a compressed CHD, from its 16 byte header on."""
    size, first, crc, length_bits, self_bits = struct.unpack_from(">I6sHBB", data)
    bits = Bits(data[16 : 16 + size])
    tree = Huffman.read(bits, codes=16, longest=8)
    kinds: list[int] = []
    last = 0
    while len(kinds) < hunks:
        kind, count = tree.decode(bits), 1
        if kind == RLE_SMALL:
            kind, count = last, 3 + tree.decode(bits)
        elif kind == RLE_LARGE:
            high = tree.decode(bits)
            kind, count = last, 19 + (high << 4) + tree.decode(bits)
        last = kind
        kinds += [kind] * count
    offset, copied, out, raw = int.from_bytes(first, "big"), 0, [], bytearray()
    for kind in kinds[:hunks]:
        length, at, check = 0, 0, 0
        if kind <= RAW:
            length = hunk_bytes if kind == RAW else bits.read(length_bits)
            at, offset, check = offset, offset + length, bits.read(16)
        elif kind in (SELF, SELF_0, SELF_1):
            copied = bits.read(self_bits) if kind == SELF else copied + (kind == SELF_1)
            kind, at = SELF, copied
        else:
            raise SourceError(f"the CHD map has type {kind}, which needs a parent file")
        out.append(Hunk(kind, length, at, check))
        raw += bytes([kind]) + length.to_bytes(3, "big") + at.to_bytes(6, "big") + check.to_bytes(2, "big")
    if binascii.crc_hqx(bytes(raw), 0xFFFF) != crc:
        raise SourceError("the CHD map does not match its CRC")
    return out


def _inflate(data: bytes, size: int) -> bytes:
    out = zlib.decompressobj(-15).decompress(data, size)
    if len(out) != size:
        raise SourceError(f"deflate gave {len(out)} of {size} bytes")
    return out


def _unlzma(data: bytes, size: int) -> bytes:
    filters = [{"id": lzma.FILTER_LZMA1, "dict_size": 1 << 20, "lc": 3, "lp": 0, "pb": 2}]
    out = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=filters).decompress(data, size)
    if len(out) != size:
        raise SourceError(f"LZMA gave {len(out)} of {size} bytes")
    return out


def decode_cd(codec: bytes, data: bytes, frames: int) -> bytes:
    """One hunk of a CD codec, as `frames` units of sector and subcode."""
    sectors = bytearray()
    if codec == b"cdfl":
        audio, used = decode_frames(data, frames * SECTOR // 4)
        sectors += audio
        subcode = _inflate(data[used:], frames * SUBCODE)
        flags = bytes((frames + 7) // 8)
    elif codec in (b"cdlz", b"cdzl"):
        head = (frames + 7) // 8
        width = 2 if frames * FRAME < 1 << 16 else 3
        flags, start = data[:head], head + width
        length = int.from_bytes(data[head:start], "big")
        unpack = _unlzma if codec == b"cdlz" else _inflate
        sectors += unpack(data[start : start + length], frames * SECTOR)
        subcode = _inflate(data[start + length :], frames * SUBCODE)
    else:
        raise SourceError(f"the codec {codec!r} is not read here")
    out = bytearray()
    for n in range(frames):
        sector = sectors[n * SECTOR : (n + 1) * SECTOR]
        if flags[n // 8] >> n % 8 & 1:
            restore(sector)
        out += sector + subcode[n * SUBCODE : (n + 1) * SUBCODE]
    return bytes(out)


class Chd:
    """A CD image of one data track."""

    def __init__(self, path: Path) -> None:
        self.file = path.open("rb")
        head = self.file.read(124)
        if len(head) != 124 or head[:16] != b"MComprHD" + struct.pack(">II", 124, 5):
            raise SourceError("the file is no CHD of version 5")
        self.codecs = [head[16 + 4 * i : 20 + 4 * i] for i in range(4)]
        self.logical, map_at, meta_at, self.hunk_bytes, unit = struct.unpack_from(">QQQII", head, 32)
        self.raw_sha1 = head[64:84].hex()
        if unit != FRAME or not self.hunk_bytes or self.hunk_bytes % FRAME or head[104:124] != bytes(20):
            raise SourceError("the CHD is no CD image without a parent")
        self.track, self.frames = self._track(meta_at)
        if self.frames * FRAME > self.logical:
            raise SourceError("the track is longer than the image")
        size = struct.unpack(">I", self._at(map_at, 4))[0]
        hunks = -(-self.logical // self.hunk_bytes)
        self.map = read_map(self._at(map_at, 16 + size), hunks, self.hunk_bytes)
        self.hunk = lru_cache(maxsize=64)(self._hunk)

    def close(self) -> None:
        self.file.close()

    def _at(self, offset: int, size: int) -> bytes:
        self.file.seek(offset)
        data = self.file.read(size)
        if len(data) != size:
            raise SourceError("the CHD ends early")
        return data

    def _track(self, at: int) -> tuple[str, int]:
        tracks = []
        while at:
            tag, length, following = struct.unpack(">4sIQ", self._at(at, 16))
            if tag == b"CHT2":
                text = self._at(at + 16, length & 0xFFFFFF).rstrip(b"\0").decode("ascii")
                tracks.append(dict(field.split(":", 1) for field in text.split()))
            at = following
        if len(tracks) != 1 or tracks[0].get("TYPE") not in TRACKS or tracks[0].get("PREGAP") != "0":
            raise SourceError(f"the CHD does not hold one plain data track: {tracks}")
        return tracks[0]["TYPE"], int(tracks[0]["FRAMES"])

    def _hunk(self, number: int) -> bytes:
        hunk = self.map[number]
        if hunk.kind == SELF:
            if hunk.offset >= number:
                raise SourceError(f"hunk {number} copies a later hunk")
            return self.hunk(hunk.offset)
        data = self._at(hunk.offset, hunk.length)
        out = data if hunk.kind == RAW else decode_cd(self.codecs[hunk.kind], data, self.hunk_bytes // FRAME)
        if binascii.crc_hqx(out, 0xFFFF) != hunk.crc:
            raise SourceError(f"hunk {number} does not match its CRC")
        return out

    def unit(self, lba: int) -> bytes:
        """The stored sector of the track: 2048 bytes for MODE1 and 2352 for the raw forms."""
        if not 0 <= lba < self.frames:
            raise SourceError(f"sector {lba} leaves the track of {self.frames}")
        number, frame = divmod(lba, self.hunk_bytes // FRAME)
        return self.hunk(number)[frame * FRAME : frame * FRAME + TRACKS[self.track][0]]

    def sector(self, lba: int) -> bytes:
        """The 2048 bytes of user data of a sector."""
        start = TRACKS[self.track][1]
        data = self.unit(lba)
        if start == 24 and (data[18] & 0x20 or data[15] != 2):
            raise SourceError(f"sector {lba} is no form 1 sector")
        return data[start : start + 2048]

    def units(self) -> Iterator[bytes]:
        for lba in range(self.frames):
            yield self.unit(lba)

    def verify(self) -> str:
        """Reads every hunk, checks the SHA-1 of the header and returns the SHA-256 of the data track."""
        whole, track = hashlib.sha1(), hashlib.sha256()
        size, per_hunk, left = TRACKS[self.track][0], self.hunk_bytes // FRAME, self.logical
        lba = 0
        for number in range(len(self.map)):
            data = self.hunk(number)
            whole.update(data[:left])
            left -= min(left, len(data))
            for frame in range(min(per_hunk, self.frames - lba)):
                track.update(data[frame * FRAME : frame * FRAME + size])
            lba += min(per_hunk, self.frames - lba)
        if whole.hexdigest() != self.raw_sha1:
            raise SourceError("the image does not match the SHA-1 of the CHD")
        return track.hexdigest()
