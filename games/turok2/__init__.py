"""The second game: one pack with its character."""

from core import clip_patch
from core.files import json_bytes
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from games.turok2 import audio, character

SOURCE = "9bf5a28d059f0a2ce8a5bfb8aaa9ba2bfbd204c1bc889198ed70fcb18db2647b"


def convert(source: Source, pack: Pack) -> None:
    entry = character.add(pack)
    listing = {"schema": "motech.pack/1", "id": pack.id, "kind": "rompack", "title": "Turok 2", "characters": [entry],
               "arenas": []}
    pack.add(f"data/{pack.id}/pack.json", json_bytes(listing), pack.sources[entry["model"]])


HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "clip-patch": clip_patch.apply}
PACKS = {"turok2": Converter("turok2", "1", "rompack", frozenset({SOURCE}), load_n64, convert, HANDLERS)}
