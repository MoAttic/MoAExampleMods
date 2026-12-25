"""The user's own source image. Its identity is its SHA-256 and never its file name."""

import hashlib
import zipfile
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from core import SourceError

ORDERS = {b"\x80\x37\x12\x40": (0, 1, 2, 3), b"\x37\x80\x40\x12": (1, 0, 3, 2), b"\x40\x12\x37\x80": (3, 2, 1, 0)}


@dataclass(frozen=True)
class Source:
    data: bytes
    identity: dict[str, Any]

    def span(self, start: int, end: int, **where: int) -> dict[str, Any]:
        """The provenance row of a byte range. `where` adds numbers of the source, such as slot and index."""
        if not 0 <= start < end <= len(self.data):
            raise SourceError(f"span {start:#x} to {end:#x} leaves the image of {len(self.data)} bytes")
        digest = hashlib.sha256(self.data[start:end]).hexdigest()
        return {**where, "start": f"0x{start:08x}", "end": f"0x{end:08x}", "sha256": digest}


def to_z64(raw: bytes) -> bytes:
    """The cartridge image in big endian order, from any of the three dump orders."""
    order = ORDERS.get(raw[:4])
    if order is None or len(raw) % 4 or len(raw) < 0x40:
        raise SourceError("the file is no Nintendo 64 image")
    out = bytearray(len(raw))
    for to, source in enumerate(order):
        out[to::4] = raw[source::4]
    return bytes(out)


def load_n64(path: Path) -> Source:
    """Reads a cartridge image, plain or as the one member of a ZIP file."""
    raw = path.read_bytes()
    if raw[:4] == b"PK\x03\x04":
        with zipfile.ZipFile(path) as archive:
            names = archive.namelist()
            if len(names) != 1:
                raise SourceError(f"the archive holds {len(names)} files and not one image")
            raw = archive.read(names[0])
    data = to_z64(raw)
    serial = data[0x3B:0x3F].decode("ascii", "replace")
    digest = hashlib.sha256(data).hexdigest()
    return Source(data, {"kind": "n64-z64", "serial": serial, "revision": data[0x3F], "size": len(data), "sha256": digest})
