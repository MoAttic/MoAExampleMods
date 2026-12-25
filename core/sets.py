"""Indexed sets and tables, the two containers of the cartridge banks. All numbers are big endian."""

import struct
from itertools import pairwise

from core import SourceError
from core.rnc import unpack

LARGEST_SET = 8192


def spans(data: bytes, at: int = 0) -> list[tuple[int, int]]:
    """The byte ranges of the members of the set at `at`: a count, count + 1 offsets, then the members."""
    if at + 8 > len(data):
        raise SourceError("the bytes are too short for a set")
    count = struct.unpack_from(">I", data, at)[0]
    head = 8 + 4 * count
    if count > LARGEST_SET or at + head > len(data):
        raise SourceError(f"a set of {count} members does not fit")
    offsets = [value & 0x7FFFFFFF for value in struct.unpack_from(f">{count + 1}I", data, at + 4)]
    if not head <= offsets[0] <= head + 64 or offsets != sorted(offsets) or at + offsets[-1] > len(data):
        raise SourceError("the offsets of a set do not rise inside it")
    return [(at + a, at + b) for a, b in pairwise(offsets)]


def plain(data: bytes) -> bytes:
    """The bytes of a member, unpacked when it is packed."""
    return unpack(data) if data[:3] == b"RNC" else data


def members(data: bytes) -> list[bytes]:
    """The members of a set that may itself be packed. The members are not unpacked."""
    data = plain(data)
    return [data[a:b] for a, b in spans(data)]


def table(data: bytes, stride: int, planes: bool, tail: int = 0) -> list[bytes]:
    """The rows of a table: the stride, the count, then the rows.

    With `planes` the bytes lie in one plane for each byte of the row. The length cannot tell the two forms apart, so the
    caller has to know. Up to 7 zero bytes may follow, or exactly `tail` bytes of any value.
    """
    if len(data) < 8 or struct.unpack_from(">I", data)[0] != stride:
        raise SourceError(f"the bytes are no table of stride {stride}")
    count = struct.unpack_from(">I", data, 4)[0]
    end = 8 + stride * count
    rest = data[end:]
    if end > len(data) or (len(rest) != tail if tail else len(rest) > 7 or any(rest)):
        raise SourceError(f"a table of {count} rows does not end where its bytes end")
    if planes:
        return [bytes(row) for row in zip(*(data[8 + k * count : 8 + (k + 1) * count] for k in range(stride)), strict=True)]
    return [data[i : i + stride] for i in range(8, end, stride)]
