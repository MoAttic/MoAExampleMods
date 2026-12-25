"""Extract, convert, apply and install, all on the machine of the user."""

import importlib
import json
import os
import pkgutil
import tempfile
from pathlib import Path

import games
from core import SourceError
from core.pack import Converter, Pack, apply_overlays
from core.skin import CLIPS

OVERLAYS = Path(__file__).resolve().parent.parent / "overlays"


def converters() -> dict[str, Converter]:
    """Every pack that some game module offers."""
    out: dict[str, Converter] = {}
    for module in pkgutil.iter_modules(games.__path__):
        for pack, converter in importlib.import_module(f"games.{module.name}").PACKS.items():
            if pack in out:
                raise SourceError(f"two games offer the pack {pack}")
            out[pack] = converter
    return out


def build(pack_id: str, converter: Converter, source_file: Path, overlays: Path = OVERLAYS) -> bytes:
    """The finished archive of one pack."""
    source = converter.read(source_file)
    if source.identity["sha256"] not in converter.sources:
        raise SourceError(f"{pack_id} has no proof for a source with SHA-256 {source.identity['sha256']}")
    pack = Pack(pack_id, source, converter.name, converter.version)
    converter.convert(source, pack)
    apply_overlays(pack, overlays / pack_id, converter.handlers)
    require_clips(pack)
    pack.finish()
    return pack.archive()


def require_clips(pack: Pack) -> None:
    """Every figure holds every clip of the pack form, and no other."""
    for path, data in pack.files.items():
        if path.endswith("/clips.json"):
            have = {row["name"] for row in json.loads(data)["clips"]}
            if wrong := have ^ set(CLIPS):
                raise SourceError(f"{path}: the figure lacks or adds the clips {sorted(wrong)}")


def install(pack_id: str, archive: bytes, ending: str, user: Path) -> Path:
    """Puts the archive into the mods folder in one step. Nothing else in the folder of the user is touched."""
    if not user.is_dir():
        raise SourceError(f"{user} is no folder. Start the game once so that it makes its own")
    folder = user / "mods" / pack_id
    folder.mkdir(parents=True, exist_ok=True)
    handle, name = tempfile.mkstemp(dir=folder, prefix=".new-")
    try:
        with os.fdopen(handle, "wb") as file:
            file.write(archive)
        os.chmod(name, 0o644)  # mkstemp makes a private file, and a shared install has other readers
        target = folder / f"{pack_id}.{ending}"
        os.replace(name, target)
    except BaseException:
        Path(name).unlink(missing_ok=True)
        raise
    return target
