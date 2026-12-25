"""The bare FLAC frames of the cdfl codec: stereo, 16 bit, no stream header. Samples come out big endian, as CHD keeps them."""

from array import array
from sys import byteorder

from core import SourceError
from core.disc.bits import Bits

FIXED: tuple[tuple[int, ...], ...] = ((), (1,), (2, -1), (3, -3, 1), (4, -6, 4, -1))
SIZES = {1: 192, **{code: 576 << code - 2 for code in range(2, 6)}, **{code: 256 << code - 8 for code in range(8, 16)}}


def _residual(bits: Bits, block: int, order: int) -> list[int]:
    method = bits.read(2)
    if method > 1:
        raise SourceError("FLAC has a reserved residual form")
    width = 4 + method
    partitions = 1 << bits.read(4)
    out: list[int] = []
    for part in range(partitions):
        count = block // partitions - (0 if part else order)
        parameter = bits.read(width)
        if parameter == (1 << width) - 1:
            size = bits.read(5)
            out += [bits.signed(size) for _ in range(count)]
            continue
        for _ in range(count):
            high = 0
            while not bits.read(1):
                high += 1
            value = high << parameter | bits.read(parameter)
            out.append(value >> 1 ^ -(value & 1))
    return out


def _subframe(bits: Bits, block: int, depth: int) -> list[int]:
    if bits.read(1):
        raise SourceError("FLAC lost its place")
    kind = bits.read(6)
    wasted = 0
    if bits.read(1):
        wasted = 1
        while not bits.read(1):
            wasted += 1
        depth -= wasted
    if kind == 0:
        out = [bits.signed(depth)] * block
    elif kind == 1:
        out = [bits.signed(depth) for _ in range(block)]
    elif 8 <= kind <= 12 or kind >= 32:
        order = kind - 8 if kind < 32 else kind - 31
        out = [bits.signed(depth) for _ in range(order)]
        shift, weights = 0, FIXED[order] if kind < 32 else ()
        if kind >= 32:
            precision = bits.read(4) + 1
            shift = bits.signed(5)
            weights = tuple(bits.signed(precision) for _ in range(order))
        for error in _residual(bits, block, order):
            out.append(error + (sum(w * out[-1 - i] for i, w in enumerate(weights)) >> shift))
    else:
        raise SourceError(f"FLAC has a reserved subframe {kind}")
    return [value << wasted for value in out]


def decode_frames(data: bytes, samples: int) -> tuple[bytes, int]:
    """`samples` stereo samples and the count of input bytes that they took."""
    bits = Bits(data)
    out = array("h")
    while len(out) < 2 * samples:
        if bits.read(15) != 0x7FFC:
            raise SourceError("no FLAC frame starts here")
        bits.read(1)
        size_code, rate_code, channels = bits.read(4), bits.read(4), bits.read(4)
        if bits.read(4) not in (0b1000, 0b0000):
            raise SourceError("the FLAC frame is not 16 bit")
        lead = bits.read(8)
        while lead & 0xC0 == 0xC0:  # the frame number, coded like UTF-8
            bits.read(8)
            lead = lead << 1 & 0xFF
        if size_code in (6, 7):
            block = bits.read(8 if size_code == 6 else 16) + 1
        elif size_code in SIZES:
            block = SIZES[size_code]
        else:
            raise SourceError("FLAC has a reserved block size")
        if rate_code >= 12:
            bits.read(8 if rate_code == 12 else 16)
        bits.read(8)  # CRC of the header; the hunk CRC covers the whole output
        if channels not in (1, 8, 9, 10):
            raise SourceError("the FLAC frame is not stereo")
        left = _subframe(bits, block, 16 + (channels == 9))
        right = _subframe(bits, block, 16 + (channels in (8, 10)))
        if channels == 8:
            right = [a - b for a, b in zip(left, right, strict=True)]
        elif channels == 9:
            left = [a + b for a, b in zip(left, right, strict=True)]
        elif channels == 10:
            mids = [(m << 1 | s & 1) for m, s in zip(left, right, strict=True)]
            left = [m + s >> 1 for m, s in zip(mids, right, strict=True)]
            right = [m - s >> 1 for m, s in zip(mids, right, strict=True)]
        bits.align()
        bits.read(16)  # CRC of the frame
        for pair in zip(left, right, strict=True):
            out.extend(pair)
    if len(out) != 2 * samples:
        raise SourceError("the FLAC frames do not fill the hunk")
    if byteorder == "little":
        out.byteswap()
    return out.tobytes(), bits.align()
