"""Rob Northen blocks, method 1 and 2. Both checksums are verified, so a wrong byte never leaves this module.

The header is 18 bytes, big endian: `RNC`, the method, the unpacked and packed size, the CRC of the unpacked bytes, the CRC
of the packed bytes, a leeway byte and a chunk count. Flag bits and raw bytes share one stream. A flag word is loaded when
its first bit is needed, and raw bytes follow the last loaded word.
"""

import struct

from core import SourceError

HEADER, LARGEST = 18, 64 << 20


def _crc_table() -> list[int]:
    table = list(range(256))
    for _ in range(8):
        table = [value >> 1 ^ (0xA001 if value & 1 else 0) for value in table]
    return table


CRC = _crc_table()


def crc16(data: bytes) -> int:
    crc = 0
    for byte in data:
        crc = crc >> 8 ^ CRC[(crc ^ byte) & 0xFF]
    return crc


class Stream:
    """Method 1 reads 16 bit little endian words from the low bit. Method 2 reads bytes from the high bit."""

    def __init__(self, data: bytes, method: int) -> None:
        self.data, self.low_first = data, method == 1
        self.at = self.word = self.left = 0

    def bit(self) -> int:
        if not self.left:
            size = 2 if self.low_first else 1
            self.word, self.left = int.from_bytes(self.raw(size, short=self.low_first), "little"), 8 * size
        self.left -= 1
        if not self.low_first:
            return self.word >> self.left & 1
        value = self.word & 1
        self.word >>= 1
        return value

    def bits(self, count: int) -> int:
        value = 0
        for i in range(count):
            value = value | self.bit() << i if self.low_first else value << 1 | self.bit()
        return value

    def raw(self, count: int, short: bool = False) -> bytes:
        chunk = self.data[self.at : self.at + count]
        if len(chunk) != count and not (short and chunk):
            raise SourceError("the packed stream ends early")
        self.at += count
        return chunk


def _copy(out: bytearray, distance: int, length: int) -> None:
    if not 1 <= distance <= len(out):
        raise SourceError(f"a match reaches {distance} bytes back and {len(out)} are written")
    for _ in range(length):
        out.append(out[-distance])


def _codes(bits: Stream) -> dict[tuple[int, int], int]:
    """A canonical prefix code, keyed by width and code."""
    widths = [bits.bits(4) for _ in range(bits.bits(5))]
    table, code = {}, 0
    for width in range(1, 17):
        for symbol in (s for s, w in enumerate(widths) if w == width):
            table[width, code] = symbol
            code += 1
        code <<= 1
    return table


def _number(table: dict[tuple[int, int], int], bits: Stream) -> int:
    code = 0
    for width in range(1, 17):
        code = code << 1 | bits.bit()
        if (width, code) in table:
            symbol = table[width, code]
            return symbol if symbol < 2 else 1 << symbol - 1 | bits.bits(symbol - 1)
    raise SourceError("no code matches the bits")


def _method1(bits: Stream, size: int) -> bytearray:
    out = bytearray()
    bits.bits(2)
    while len(out) < size:
        runs, distances, lengths = _codes(bits), _codes(bits), _codes(bits)
        for pair in range(bits.bits(16) - 1, -1, -1):
            out += bits.raw(_number(runs, bits))
            if pair:
                distance = _number(distances, bits) + 1
                _copy(out, distance, _number(lengths, bits) + 2)
    return out


def _far(bits: Stream) -> int:
    """The high byte of a match distance."""
    if not bits.bit():
        return 0
    high = bits.bit()
    if bits.bit():
        high = high << 1 | bits.bit() | 4
        return high if bits.bit() else high << 1 | bits.bit()
    return high or 2 | bits.bit()


def _method2(bits: Stream, size: int) -> bytearray:
    out = bytearray()
    bits.bits(2)
    while len(out) < size:
        if not bits.bit():
            out += bits.raw(1)
            continue
        high = 0
        if not bits.bit():
            length = 4 + bits.bit()
            if bits.bit():
                length = (length - 1) * 2 + bits.bit()
                if length == 9:
                    out += bits.raw(bits.bits(4) * 4 + 12)
                    continue
            high = _far(bits)
        elif not bits.bit():
            length = 2
        else:
            length = 3
            if bits.bit():
                length = bits.raw(1)[0] + 8
                if length == 8:
                    if bits.bit():
                        continue
                    break
            high = _far(bits)
        _copy(out, (high << 8 | bits.raw(1)[0]) + 1, length)
    return out


def unpack(block: bytes) -> bytes:
    """The unpacked bytes of one block."""
    if len(block) < HEADER or block[:3] != b"RNC" or block[3] not in (1, 2):
        raise SourceError("the bytes are no RNC block of method 1 or 2")
    size, packed, plain_crc, packed_crc = struct.unpack_from(">IIHH", block, 4)
    stream = bytes(block[HEADER : HEADER + packed])
    if size > LARGEST or len(stream) != packed:
        raise SourceError("the sizes of the RNC header do not fit")
    if crc16(stream) != packed_crc:
        raise SourceError("the packed bytes fail their checksum")
    out = bytes((_method1 if block[3] == 1 else _method2)(Stream(stream, block[3]), size))
    if len(out) != size or crc16(out) != plain_crc:
        raise SourceError("the unpacked bytes fail their size or checksum")
    return out
