"""Joins the pieces of Rage Wars levels to one mesh for each level, for a bake or for an artist.

Usage: python3 -m tools.ragewars_level <pack file or unpacked folder> <output folder> <level number>...
Writes ragewars-NNNN.glb for each level and prints what it holds.
"""

import json
import sys
import zipfile
from pathlib import Path

from core import SourceError
from games.ragewars.join import Read, level_glb


def reader(pack: Path) -> Read:
    """Reads files of a pack by their path, from a pk3 file or from a folder."""
    if pack.is_dir():
        return lambda name: (pack / name).read_bytes()
    archive = zipfile.ZipFile(pack)
    return archive.read


def main(arguments: list[str]) -> None:
    if len(arguments) < 3:
        raise SystemExit(__doc__)
    read, out = reader(Path(arguments[0])), Path(arguments[1])
    for level in map(int, arguments[2:]):
        try:
            data, held = level_glb(read, level)
        except (KeyError, FileNotFoundError) as error:
            raise SourceError(f"level {level} needs a file that the pack does not hold: {error}") from error
        (out / f"ragewars-{level:04d}.glb").write_bytes(data)
        print(json.dumps({"level": level, "bytes": len(data), **held}))


if __name__ == "__main__":
    main(sys.argv[1:])
