"""The ADPCM of the sound processor: 16 byte blocks of 28 samples, as in VAG files and in most game sound banks."""

import struct
from dataclasses import dataclass

from core import SourceError

FILTERS = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))  # in 64ths
END, REPEAT, LOOP_START, END_MARK = 1, 2, 4, 7


@dataclass(frozen=True)
class Sound:
    pcm: bytes  # mono, signed 16 bit, little endian
    loop_start: int | None  # sample of the loop, only for a sound that repeats


def decode(data: bytes) -> Sound:
    """One channel, up to its end flag or the end of the data. A stream of several channels is split by the caller."""
    if not data or len(data) % 16:
        raise SourceError(f"{len(data)} bytes are no whole ADPCM blocks")
    out: list[int] = []
    first = second = 0
    loop = None
    for at in range(0, len(data), 16):
        head, flags = data[at], data[at + 1]
        shift, index = head & 15, head >> 4
        if flags == END_MARK:
            break
        if index >= len(FILTERS) or shift > 12 or flags > 7:
            raise SourceError(f"the ADPCM block at {at:#x} has filter {index}, shift {shift} and flags {flags}")
        if flags & LOOP_START:
            loop = len(out)
        near, far = FILTERS[index]
        for byte in data[at + 2 : at + 16]:
            for nibble in (byte & 15, byte >> 4):
                value = (nibble - (nibble & 8) * 2 << 12 >> shift) + (first * near + second * far + 32 >> 6)
                value = max(-32768, min(32767, value))
                out.append(value)
                first, second = value, first
        if flags & END:
            return Sound(struct.pack(f"<{len(out)}h", *out), loop if flags & REPEAT else None)
    return Sound(struct.pack(f"<{len(out)}h", *out), None)
