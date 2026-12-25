"""The first game: one pack, `turok1`, with the arenas of Level 1 and the player character."""

from typing import Any

from bake.seeded import apply as spawns
from core import clip_patch
from core.files import json_bytes
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from core.seeded import by_target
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


SEEDED = by_target({"lights.json": lights.lights, "camera_tour.json": lights.camera, "spawns.json": spawns})
HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "seeded": SEEDED, "clip-patch": clip_patch.apply}
PACKS = {level.PACK_ID: Converter(level.PACK_ID, "1", "rompack", level.SOURCES, load_n64, convert, HANDLERS)}
