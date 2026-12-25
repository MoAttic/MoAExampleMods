"""Synthetic input for the tests, built in code."""

import struct

from core.image import Source, to_z64
from core.pack import sha256
from core.rnc import crc16


def cartridge(size: int = 0x100) -> bytes:
    data = bytearray(range(256)) * (size // 256)
    data[:4] = b"\x80\x37\x12\x40"
    data[0x3B:0x40] = b"NTST\x02"
    return bytes(data)


def source() -> Source:
    data = to_z64(cartridge())
    return Source(data, {"kind": "n64-z64", "size": len(data), "sha256": sha256(data), "serial": "NTST", "revision": 2})


def make_set(members: list[bytes]) -> bytes:
    at = 8 + 4 * len(members)
    offsets = [at]
    for member in members:
        offsets.append(offsets[-1] + len(member))
    return struct.pack(f">I{len(offsets)}I", len(members), *offsets) + b"".join(members)


def block(method: int, plain: bytes, stream: bytes) -> bytes:
    return b"RNC" + bytes([method]) + struct.pack(">IIHHH", len(plain), len(stream), crc16(plain), crc16(stream), 1) + stream


class Writer:
    """Mixes flag bits and raw bytes in the order that the reader takes them."""

    def __init__(self, method: int) -> None:
        self.size = 2 if method == 1 else 1
        self.data, self.word, self.used = bytearray(), 0, 0

    def bits(self, text: str) -> None:
        """Bits in reading order, written as 0 and 1."""
        for bit in text.replace(" ", ""):
            if not self.used:
                self.word = len(self.data)
                self.data += bytes(self.size)
            place = self.used if self.size == 2 else 7 - self.used
            self.data[self.word + place // 8] |= int(bit) << place % 8
            self.used = (self.used + 1) % (8 * self.size)

    def number(self, value: int, width: int) -> None:
        """A method 1 number, low bit first."""
        self.bits("".join(str(value >> i & 1) for i in range(width)))
