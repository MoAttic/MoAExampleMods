"""The first game: one pack, `turok1`, with the arenas of Level 1 and the player character."""

from typing import Any

from bake.seeded import apply as spawns
from core import SourceError, clip_patch
from core.files import json_bytes
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from games.turok1 import audio, character, level, lights


def convert(source: Source, pack: Pack) -> None:
    arenas = level.convert(source, pack)
    entry = character.add(pack)
    document = {
        "schema": "motech.pack/1", "id": pack.id, "kind": "rompack", "title": "Turok: Dinosaur Hunter",
        "characters": [entry], "arenas": arenas,
    }
    listed = [arena["level"] for arena in arenas] + [entry["model"]]
    rows = [row for path in listed for row in pack.sources[path]]
    pack.add(f"data/{pack.id}/pack.json", json_bytes(document), [r for n, r in enumerate(rows) if r not in rows[:n]])


# A `seeded` overlay is told apart by the file that it writes.
SEEDED = {"lights.json": lights.lights, "camera_tour.json": lights.camera, "spawns.json": spawns}


def seeded(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
    name = entry["to"].rsplit("/", 1)[-1]
    if name not in SEEDED:
        raise SourceError(f"{entry['file']}: no seeded overlay writes {name}")
    SEEDED[name](pack, entry, data)


HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "seeded": seeded, "clip-patch": clip_patch.apply}
PACKS = {level.PACK_ID: Converter(level.PACK_ID, "1", "rompack", level.SOURCES, load_n64, convert, HANDLERS)}
