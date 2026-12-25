"""Refuses game content in a repository: python3 -m tools.clean_gate [folder]

It reads every tracked file and every file that git would add. A file is judged by its bytes and never by its name.
"""

import re
import subprocess
import sys
from pathlib import Path

from core import SourceError
from core.image import ORDERS
from core.pack import read_overlays

LARGEST = 1 << 20
LONGEST_LINE = 2000
NAV_MAGIC = b"MTNV"  # the header of overlays/<pack>/nav/<arena>/navmesh.bin, the one binary file allowed
NAV_PATH = r"overlays/[^/]+/nav/[a-z0-9][a-z0-9_-]{0,63}/navmesh\.bin"  # the arena part has the form of an id
MAGIC = {
    b"\x89PNG": "a PNG image", b"\xff\xd8\xff": "a JPEG image", b"GIF8": "a GIF image", b"DDS ": "a DDS texture",
    b"\xabKTX": "a KTX texture", b"RIFF": "a WAV or AVI file", b"OggS": "an Ogg file", b"fLaC": "a FLAC file",
    b"ID3": "an MP3 file", b"MThd": "a MIDI file", b"VAGp": "a VAG sound", b"glTF": "a glTF model",
    **dict.fromkeys(ORDERS, "a cartridge image"),
    b"RNC\x01": "a packed cartridge block", b"RNC\x02": "a packed cartridge block", b"MComprHD": "a CHD disc",
    b"PK\x03\x04": "an archive", b"\x1f\x8b": "an archive", b"7z\xbc\xaf": "an archive", b"\x7fELF": "a program",
}


def judge(path: str, data: bytes) -> str | None:
    """Why the file may not be tracked, or None."""
    for magic, what in MAGIC.items():
        if data.startswith(magic):
            return f"{path}: {what}"
    if data[0x8001:0x8006] == b"CD001":
        return f"{path}: a disc image"
    if len(data) > LARGEST:
        return f"{path}: {len(data)} bytes, over 1 MiB"
    if re.fullmatch(NAV_PATH, path):
        return None if data.startswith(NAV_MAGIC) else f"{path}: no {NAV_MAGIC.decode()} header"
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        return f"{path}: binary content"
    if "\0" in text:
        return f"{path}: binary content"
    if max(map(len, text.split("\n"))) > LONGEST_LINE:
        return f"{path}: a line over {LONGEST_LINE} characters, which can hide content"
    return None


def findings(root: Path) -> list[str]:
    command = ["git", "-C", str(root), "ls-files", "-z", "--cached", "--others", "--exclude-standard"]
    names = [n for n in subprocess.run(command, check=True, capture_output=True).stdout.decode().split("\0") if n]
    out = []
    for name in sorted(set(names)):
        if (root / name).is_symlink():
            out.append(f"{name}: a symbolic link")
        elif (root / name).is_file() and (why := judge(name, (root / name).read_bytes())):
            out.append(why)
    for pack in sorted({"/".join(n.split("/")[:2]) for n in names if n.startswith("overlays/") and n.count("/") > 1}):
        try:
            read_overlays(root / pack)
        except (SourceError, OSError, ValueError) as error:
            out.append(f"{pack}: {error}")
    return out


if __name__ == "__main__":
    found = findings(Path(sys.argv[1] if len(sys.argv) > 1 else "."))
    print("\n".join(found) or "clean_gate: clean")
    sys.exit(bool(found))
