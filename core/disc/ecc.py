"""Puts back the sync pattern and the P and Q parity that the CD codecs of CHD leave out of a sector.

Both parities run over many columns at once: a column vector is one integer of one byte for each column.
"""

from functools import reduce
from operator import itemgetter

SYNC = b"\0" + b"\xff" * 10 + b"\0"
ONES = int.from_bytes(b"\x01" * 86, "big")


def _double(vector: int) -> int:
    """Each byte times 2 in GF(256) with the polynomial 0x11d."""
    return ((vector & ONES * 0x7F) << 1) ^ ((vector >> 7 & ONES) * 0x1D)


def _log_divide() -> bytes:
    """Maps x * 3 back to x."""
    table = bytearray(256)
    for x in range(256):
        table[x ^ ((x << 1) ^ (0x11D if x & 0x80 else 0))] = x
    return bytes(table)


THIRD = _log_divide()


def _parity(rows: list[bytes]) -> bytes:
    """The two parity bytes of every column, first all first bytes, then all second bytes."""
    words = [int.from_bytes(row, "big") for row in rows]
    weighted = reduce(lambda a, word: _double(a ^ word), words, 0)
    plain = reduce(int.__xor__, words, 0)
    width = len(rows[0])
    first = (_double(weighted) ^ plain).to_bytes(width, "big").translate(THIRD)
    return first + (int.from_bytes(first, "big") ^ plain).to_bytes(width, "big")


# Q walks diagonals: 52 columns of 43 bytes out of the 2236 bytes of header, data and P.
DIAGONALS = [itemgetter(*(((major >> 1) * 86 + (major & 1) + minor * 88) % 2236 for major in range(52))) for minor in range(43)]


def restore(sector: bytearray) -> None:
    sector[:12] = SYNC
    area = bytearray(sector[12:])
    if sector[15] == 2:  # mode 2 leaves the address out of the parity
        area[:4] = bytes(4)
    area[2064:2236] = _parity([bytes(area[86 * row : 86 * row + 86]) for row in range(24)])
    sector[2076:2248] = area[2064:2236]
    sector[2248:2352] = _parity([bytes(pick(area)) for pick in DIAGONALS])
