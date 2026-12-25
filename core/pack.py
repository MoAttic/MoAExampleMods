"""A pack under construction: its files, where each came from, the overlays on top and the finished archive."""

import hashlib
import io
import json
import re
import zipfile
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.image import Source
from core.schema import check, check_pack_file, load

# Folder, pack id, then the file. MoTech masks a mod that holds a file of another one, so every path carries the pack id.
PATH = r"[a-z]+/([a-z0-9][a-z0-9_-]{0,63})(/[a-z0-9_-]([a-z0-9_.-]*[a-z0-9_-])?)+"
# The folders and endings that MoTech reads (src/pack/validate.c), with its size limits in MiB.
LAYOUT = {
    **{("images", e): m for e, m in ((".png", 32), (".txt", 1))},
    **{("textures", e): m for e, m in ((".png", 32), (".txt", 1))},
    **{("data", e): m for e, m in ((".json", 8), (".txt", 1), (".bin", 32), (".cfg", 1))},
    **{("levels", e): m for e, m in ((".json", 8), (".bin", 32), (".glb", 64))},
    **{("audio", e): m for e, m in ((".wav", 64), (".mid", 4))},
    **{("fonts", ".png"): 32, ("music", ".mid"): 4, ("models", ".glb"): 64},
}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


class Pack:
    """Files are added once. `finish` writes the manifest and closes the pack."""

    def __init__(self, pack_id: str, source: Source, converter: str, version: str) -> None:
        self.id, self.manifest = pack_id, f"data/{pack_id}/extract-manifest.json"
        self.source, self.converter = source, {"name": converter, "version": version}
        self.files: dict[str, bytes] = {}
        self.sources: dict[str, list[dict[str, Any]]] = {}
        self.overlays: list[dict[str, str]] = []

    def add(self, path: str, data: bytes, sources: list[dict[str, Any]]) -> None:
        """Adds one file. `sources` holds the rows of Source.span, or the overlay it came from."""
        limit = LAYOUT.get((path.split("/")[0], Path(path).suffix))
        form = re.fullmatch(PATH, path)
        if limit is None or form is None or form[1] != self.id or len(path) > 255:
            raise SourceError(f"{path}: MoTech reads no such path, or it is not under the pack id {self.id}")
        if path in self.files or self.manifest in self.files:
            raise SourceError(f"{path}: the file exists or the pack is finished")
        if not data or len(data) > limit << 20 or not sources:
            raise SourceError(f"{path}: the file is empty, too large or has no source")
        if path.endswith(".json"):
            check_pack_file(path, data)
        self.files[path], self.sources[path] = data, sources

    def finish(self) -> dict[str, Any]:
        """Writes the manifest. It names no time, host, user or folder, so equal input gives an equal pack."""
        tree = hashlib.sha256()
        for path in sorted(self.files):
            if path.endswith(".json"):
                check_pack_file(path, self.files[path])  # an overlay may have rewritten it after `add` checked it
            tree.update(path.encode() + b"\0" + hashlib.sha256(self.files[path]).digest())
        manifest = {
            "schema": "modinstaller.extract-manifest/1", "converter": self.converter, "source": self.source.identity,
            "overlays": self.overlays, "output_sha256": tree.hexdigest(),
            "files": {p: {"sha256": sha256(d), "sources": self.sources[p]} for p, d in self.files.items()},
        }
        self.add(self.manifest, json_bytes(manifest), [{"made": "manifest"}])
        return manifest

    def archive(self) -> bytes:
        """The finished pack as a stored ZIP file, the one form that the game reads."""
        if self.manifest not in self.files:
            raise SourceError("the pack is not finished")
        out = io.BytesIO()
        with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as archive:
            for path in sorted(self.files):
                entry = zipfile.ZipInfo(path)
                entry.create_system = 3
                archive.writestr(entry, self.files[path])
        return out.getvalue()


Handler = Callable[[Pack, dict[str, Any], bytes], None]


@dataclass(frozen=True)
class Converter:
    """What a game module offers for one pack id. `handlers` apply the overlay kinds that change converted files."""

    name: str
    version: str
    ending: str  # rompack for a cartridge source, modpak for a disc source
    sources: frozenset[str]  # SHA-256 of each source it was proved on
    read: Callable[[Path], Source]
    convert: Callable[[Source, Pack], None]
    handlers: dict[str, Handler] = field(default_factory=dict)


def read_overlays(folder: Path) -> list[tuple[dict[str, Any], bytes]]:
    """The entries of overlay.json with their bytes. Each file is listed once and each listed file is unchanged."""
    index = json.loads((folder / "overlay.json").read_text(encoding="utf-8"))
    check(index, load("overlay"), str(folder.name))
    found = {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()} - {"overlay.json"}
    listed = [entry["file"] for entry in index["files"]]
    if index["pack"] != folder.name or sorted(listed) != sorted(found):
        raise SourceError(f"{folder.name}: the index does not list exactly the files {sorted(found ^ set(listed))}")
    out = []
    for entry in index["files"]:
        data = (folder / entry["file"]).read_bytes()
        if sha256(data) != entry["sha256"]:
            raise SourceError(f"{entry['file']}: the overlay changed after it was listed")
        out.append((entry, data))
    return out


def apply_overlays(pack: Pack, folder: Path, handlers: dict[str, Handler]) -> None:
    """Lays the overlays on the converted files. An overlay made for another base is refused."""
    for entry, data in read_overlays(folder):
        base, name = entry["base"], entry["file"]
        have = pack.source.identity["sha256"] if base["path"] == "source" else sha256(pack.files.get(base["path"], b""))
        if have != base["sha256"]:
            raise SourceError(f"{name}: made for {base['path']} {base['sha256'][:12]}, and this one is {have[:12]}")
        row = {"path": f"overlays/{folder.name}/{name}", "sha256": entry["sha256"]}
        if entry["kind"] == "place":
            pack.add(entry["to"], data, [{"overlay": row["path"]}])
        elif entry["kind"] in handlers:
            handlers[entry["kind"]](pack, entry, data)
        else:
            raise SourceError(f"{name}: no handler applies the kind {entry['kind']}")
        pack.overlays.append(row)
