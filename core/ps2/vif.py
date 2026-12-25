"""Walks a VIF packet stream and unpacks its UNPACK data, with the STCYCL, STMOD, STMASK, STROW and STCOL state.

Values are integers as VU memory receives them. A 32 bit value is its raw word, so the caller decides if it is a float.
A filling write (WL over CL) and every command outside of the VIF1 set are errors.
"""

import struct
from dataclasses import dataclass

from core import SourceError

NO_DATA = {0x00, 0x02, 0x03, 0x04, 0x06, 0x07, 0x10, 0x11, 0x13, 0x14, 0x15, 0x17}  # NOP to MSCNT
STCYCL, STMOD, STMASK, STROW, STCOL, MPG, DIRECT, DIRECTHL = 0x01, 0x05, 0x20, 0x30, 0x31, 0x4A, 0x50, 0x51


@dataclass(frozen=True)
class Unpack:
    at: int  # byte of the VIFcode in the stream
    address: int  # quadword of VU memory
    add_tops: bool
    cycle: int
    write: int
    rows: list[tuple[int | None, ...]]  # one vector of 4 fields for each write; None is a field that is not written


def _elements(data: bytes, bits: int, unsigned: bool, count: int) -> list[int]:
    code = {8: "b", 16: "h", 32: "I"}[bits]
    if unsigned:
        code = code.upper()
    return list(struct.unpack_from(f"<{count}{code}", data))


class _State:
    def __init__(self) -> None:
        self.cycle, self.write, self.mode, self.mask = 1, 1, 0, 0
        self.row, self.col = [0, 0, 0, 0], [0, 0, 0, 0]

    def put(self, step: int, values: list[int], masked: bool) -> tuple[int | None, ...]:
        """One written vector. `step` is its place in the write cycle."""
        out: list[int | None] = []
        for field, value in enumerate(values):
            form = self.mask >> 2 * (4 * min(step, 3) + field) & 3 if masked else 0
            if form == 0 and self.mode:
                value = (value + self.row[field]) & 0xFFFFFFFF
                if self.mode == 2:
                    self.row[field] = value
                value -= (value & 0x80000000) << 1
            out.append([value, self.row[field], self.col[min(step, 3)], None][form])
        return tuple(out)


def unpack_stream(stream: bytes) -> list[Unpack]:
    """Every UNPACK of the stream, in order. DIRECT and MPG data is skipped."""
    state, out, at = _State(), [], 0

    def take(size: int) -> bytes:
        nonlocal at
        if at + size > len(stream):
            raise SourceError("the VIF stream ends inside a packet")
        at += size
        return stream[at - size : at]

    while at < len(stream):
        start = at
        word = struct.unpack("<I", take(4))[0]
        command, num, immediate = word >> 24 & 0x7F, word >> 16 & 0xFF, word & 0xFFFF
        if command >= 0x60:
            columns, width = (command >> 2 & 3) + 1, command & 3
            if width == 3 and columns != 4:
                raise SourceError(f"VIF has no UNPACK {command:#x}")
            if state.write > state.cycle:
                raise SourceError("a filling write is not read here")
            count, unsigned = num or 256, bool(immediate & 0x4000)
            if width == 3:  # V4-5: one colour of 5, 5, 5 and 1 bits
                packed = _elements(take(2 * count + 3 & ~3), 16, True, count)
                vectors = [[(p & 31) << 3, (p >> 5 & 31) << 3, (p >> 10 & 31) << 3, (p >> 15) << 7] for p in packed]
            else:
                bits = 32 >> width
                size = columns * count * bits // 8
                flat = _elements(take(size + 3 & ~3), bits, unsigned and bits < 32, columns * count)
                vectors = [flat[columns * n : columns * (n + 1)] for n in range(count)]
                # S repeats to all fields; V2 and V3 leave the rest as zero, where the hardware leaves leftovers.
                vectors = [v * 4 if columns == 1 else v + [0] * (4 - columns) for v in vectors]
            rows = [state.put(n % state.write, v, bool(command & 0x10)) for n, v in enumerate(vectors)]
            out.append(Unpack(start, immediate & 0x3FF, bool(immediate & 0x8000), state.cycle, state.write, rows))
        elif command == STCYCL:
            state.cycle, state.write = immediate & 0xFF, immediate >> 8
        elif command == STMOD:
            state.mode = immediate & 3
            if state.mode == 3:
                raise SourceError("VIF mode 3 is not defined")
        elif command == STMASK:
            state.mask = struct.unpack("<I", take(4))[0]
        elif command == STROW:
            state.row = list(struct.unpack("<4I", take(16)))
        elif command == STCOL:
            state.col = list(struct.unpack("<4I", take(16)))
        elif command == MPG:
            take(8 * (num or 256))
        elif command in (DIRECT, DIRECTHL):
            take(16 * (immediate or 65536))
        elif command not in NO_DATA:
            raise SourceError(f"{command:#04x} at {start:#x} is no VIF command")
    return out
