"""The ISO 9660 file system of a disc, read through any source of 2048 byte sectors, such as `Chd.sector`."""

import struct
from collections.abc import Callable
from dataclasses import dataclass

from core import SourceError

BLOCK = 2048
DIRECTORY, MULTI_EXTENT = 0x02, 0x80


@dataclass(frozen=True)
class Entry:
    lba: int
    size: int
    directory: bool


def _records(data: bytes) -> list[tuple[str, Entry]]:
    out, at = [], 0
    while at < len(data):
        length = data[at]
        if not length:  # records never cross a sector, so the rest of this one is empty
            at = (at // BLOCK + 1) * BLOCK
            continue
        record = data[at : at + length]
        if length < 34 or len(record) != length or 33 + record[32] > length:
            raise SourceError("a directory record is damaged")
        lba, size, flags = struct.unpack_from("<I", record, 2)[0], struct.unpack_from("<I", record, 10)[0], record[25]
        if flags & MULTI_EXTENT or record[26] or record[27]:
            raise SourceError("a file of several extents or interleaved blocks is not read here")
        name = record[33 : 33 + record[32]]
        if name not in (b"\0", b"\1"):
            text = name.decode("ascii").split(";")[0].rstrip(".")
            out.append((text, Entry(lba, size, bool(flags & DIRECTORY))))
        at += length
    return out


class Iso:
    def __init__(self, sector: Callable[[int], bytes]) -> None:
        self.sector = sector
        volume = sector(16)
        if volume[:7] != b"\x01CD001\x01" or struct.unpack_from("<H", volume, 128)[0] != BLOCK:
            raise SourceError("sector 16 is no ISO 9660 primary volume of 2048 byte blocks")
        self.volume = volume[40:72].decode("ascii").rstrip()
        lba, size = struct.unpack_from("<I", volume, 158)[0], struct.unpack_from("<I", volume, 166)[0]
        self.files: dict[str, Entry] = {}
        pending, seen = [("", Entry(lba, size, True))], set()
        while pending:
            folder, entry = pending.pop()
            if entry.lba in seen:
                raise SourceError("the directories form a loop")
            seen.add(entry.lba)
            for name, child in _records(self._extent(entry, 0, entry.size)):
                path = folder + name
                if child.directory:
                    pending.append((path + "/", child))
                else:
                    self.files[path] = child

    def _extent(self, entry: Entry, start: int, end: int) -> bytes:
        first, last = start // BLOCK, -(-end // BLOCK)
        data = b"".join(self.sector(entry.lba + n) for n in range(first, last))
        return data[start - first * BLOCK : end - first * BLOCK]

    def read(self, path: str, start: int = 0, end: int | None = None) -> bytes:
        """The bytes of a file, or of a range of it. The path is exact, with `/` and without the version."""
        entry = self.files.get(path)
        if entry is None:
            raise SourceError(f"the disc has no file {path}")
        end = entry.size if end is None else end
        if not 0 <= start <= end <= entry.size:
            raise SourceError(f"{start:#x} to {end:#x} leaves {path} of {entry.size} bytes")
        return self._extent(entry, start, end)
