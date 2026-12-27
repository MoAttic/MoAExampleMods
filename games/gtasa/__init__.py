"""The disc of the third source: one pack, `gtasa`, with the player character and Big Smoke.

The source is the CHD of the North American release 1.03. Its identity is the SHA-256 of the file and of its unpacked
data track. A provenance row names the file of the disc, the entry in it and the byte range.
"""

import hashlib
from dataclasses import dataclass, replace
from pathlib import Path
from typing import Any

from core import SourceError, clip_patch
from core.catalog import Preview, add_listing
from core.disc.chd import Chd
from core.disc.iso9660 import Iso
from core.image import Source
from core.n64audio import cue_handler
from core.pack import Converter, Handler, Pack, sha256
from core.skin import Figure, write
from games.gtasa import audio, character, ifp, rw

PACK_ID = "gtasa"
SERIAL = "SLUS_209.46"
SOURCES = frozenset({"3327c6ac90120448e3514f00f54234dfa0232a557b147a79be602d87076784b7"})
PLAYER, MODELS, PED = "MODELS/PLAYER.IMG", "MODELS/GTA3.IMG", "ANIM/PED.IFP"
SWIM = "swim.ifp"  # the entry of MODELS that holds the swim clips
# Clip of the pack to the animation of the game, the armed one where the game has it. The overlay makes `climb` and
# `shoot`. The swim strokes are of SWIM, the rest are of PED.
CLIPS = {
    "portrait": "IDLE_armed", "idle_breath": "IDLE_HBHB", "run": "run_armed", "run_back": "GunMove_BWD",
    "strafe_left": "GunMove_L", "strafe_right": "GunMove_R", "swim_idle": "Swim_Tread",
    "swim_forward": "Swim_Breast", "pain": "HIT_walk", "death": "KO_shot_front",
}
MISSING = ("jump", "climb", "shoot")  # the disc's glide pose tears a mesh that binds each vertex to one joint
# The body parts of the player as the story starts: mesh, then the textures that lie on each other, skin first.
OUTFIT = (
    ("head", ["player_face"]), ("vest", ["player_torso", "vest"]), ("jeans", ["jeansdenim"]),
    ("sneaker", ["sneakerbincblk"]), ("hands", ["hands"]),
)
BUILD = "Normal"
# The bay of character select for each fighter, read on the portrait that its clip overlay makes.
PREVIEWS = {
    "cj": Preview(yaw=-4, zoom=1.12, right=0.04, up=-0.044),
    "big_smoke": Preview(yaw=-4, zoom=0.96, right=-0.025, up=-0.044),
}


@dataclass(frozen=True)
class Disc(Source):
    """A disc is read by ranges and never as one block, so `data` is empty and a row names the file."""

    iso: Iso
    banks: audio.Banks

    def span(self, start: int, end: int, **where: int) -> dict[str, Any]:
        """The row of a sound of the banks, for the cue handler. `index` is its number."""
        sound = self.banks.sound(where["index"])
        if (start, end) != (sound.start, sound.start + sound.length):
            raise SourceError(f"the range does not belong to sound {where['index']}")
        return row(sound.file, sound.entry, start, sound.data)


def row(file: str, entry: str, start: int, data: bytes) -> dict[str, Any]:
    return {"file": file, "entry": entry, "start": f"0x{start:08x}", "end": f"0x{start + len(data):08x}",
            "sha256": sha256(data)}


def disc(iso: Iso, identity: dict[str, Any]) -> Disc:
    if SERIAL not in iso.files:
        raise SourceError(f"the disc has no boot program {SERIAL}")
    return Disc(b"", identity, iso, audio.Banks(iso))


def read(path: Path) -> Disc:
    """Hashes the file and its data track, and checks the SHA-1 that the CHD holds of itself."""
    with path.open("rb") as file:
        digest = hashlib.file_digest(file, "sha256").hexdigest()
    chd = Chd(path)
    identity = {"kind": "ps2-chd", "serial": SERIAL, "size": path.stat().st_size, "sha256": digest}
    identity["track_sha256"] = chd.verify()
    return disc(Iso(chd.sector), identity)


class Files:
    """The entries of the archives of one disc, with the provenance row of every entry that was read."""

    def __init__(self, iso: Iso) -> None:
        self.iso = iso
        self.archives: dict[str, dict[str, tuple[int, int]]] = {}
        self.rows: list[dict[str, Any]] = []

    def entry(self, path: str, name: str) -> bytes:
        if path not in self.archives:
            self.archives[path] = rw.archive(self.iso, path)
        if name not in self.archives[path]:
            raise SourceError(f"{path} has no entry {name}")
        start, end = self.archives[path][name]
        data = self.iso.read(path, start, end)
        self.rows.append(row(path, name, start, data))
        return data

    def file(self, path: str) -> bytes:
        data = self.iso.read(path)
        self.rows.append(row(path, path.rsplit("/", 1)[-1], 0, data))
        return data

    def texture(self, path: str, stem: str) -> tuple[int, int, bytes]:
        """The one texture of a dictionary that is not made for a fat or a muscular build."""
        found = rw.textures(self.entry(path, f"{stem}.txd"))
        plain = [value for name, value in found.items() if not name.endswith(("_fat", "_ripped"))]
        if len(plain) != 1:
            raise SourceError(f"{stem}.txd holds {len(plain)} textures of the normal build")
        return plain[0]


def motions(files: Files) -> dict[str, character.Motion]:
    """Every clip of the pack. Its number is the place of the animation in its package."""
    found: dict[str, character.Motion] = {}
    for data in (files.file(PED), files.entry(MODELS, SWIM)):
        for number, (name, tracks) in enumerate(ifp.package(data)):
            found.setdefault(name, character.Motion(number, tracks))
    if absent := sorted(set(CLIPS.values()) - set(found)):
        raise SourceError(f"the animation packages do not hold {absent}")
    return {clip: found[name] for clip, name in CLIPS.items()}


def player(files: Files, clips: dict[str, character.Motion]) -> Figure:
    parts, textures = [], {}
    for number, (part, layers) in enumerate(OUTFIT):
        parts.append((rw.mesh(files.entry(PLAYER, f"{part}.dff"), BUILD), number))
        image = files.texture(PLAYER, layers[0])
        for layer in layers[1:]:
            image = character.cover(image, files.texture(PLAYER, layer))
        textures[number] = image
    return character.figure("cj", "CJ", parts, textures, clips)


def smoke(files: Files, clips: dict[str, character.Motion]) -> Figure:
    number = len(OUTFIT)
    mesh = rw.mesh(files.entry(MODELS, "smoke.dff"))
    return character.figure("big_smoke", "Big Smoke", [(mesh, number)], {number: files.texture(MODELS, "smoke")}, clips)


def convert(source: Source, pack: Pack) -> None:
    if not isinstance(source, Disc):
        raise SourceError("this pack is made from a disc")
    fighters = []
    for make in (player, smoke):  # CJ first
        files = Files(source.iso)
        entry = write(pack, make(files, motions(files)), files.rows)
        fighters.append(replace(entry, preview=PREVIEWS[entry.id]))
    add_listing(pack, "modpak", "San Andreas", fighters, [])


def _banks(source: Source) -> Any:
    if not isinstance(source, Disc):
        raise SourceError("this catalog is made for a disc")
    return source.banks, source.banks.voices


HANDLERS: dict[str, Handler] = {"cues": cue_handler(_banks), "clip-patch": clip_patch.apply}
PACKS = {PACK_ID: Converter(PACK_ID, "5", "modpak", SOURCES, read, convert, HANDLERS)}
