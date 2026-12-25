"""The third game: one pack with its character and its arena."""

from bake.seeded import apply as spawns
from core import clip_patch
from core.files import json_bytes
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from core.seeded import by_target
from games.turok3 import audio, character, level, lights

SOURCE = "26520b99cbadf6a2f095ec94d898907901a9541703c34976f5f8c926bc90b706"


def convert(source: Source, pack: Pack) -> None:
    entry = character.add(pack)
    arenas = level.convert(source, pack)
    listing = {"schema": "motech.pack/1", "id": pack.id, "kind": "rompack", "title": "Turok 3", "characters": [entry],
               "arenas": arenas}
    pack.add(f"data/{pack.id}/pack.json", json_bytes(listing), pack.sources[entry["model"]])


SEEDED = by_target({"spawns.json": spawns, "lights.json": lights.lights, "camera_tour.json": lights.camera})
HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "seeded": SEEDED, "clip-patch": clip_patch.apply}
PACKS = {"turok3": Converter("turok3", "2", "rompack", frozenset({SOURCE}), load_n64, convert, HANDLERS)}
