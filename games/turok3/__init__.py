"""The third game: one pack with its character and its arena."""

from bake.seeded import apply as spawns
from core import clip_patch, n64music
from core.catalog import add_listing
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from core.seeded import by_target
from games.turok3 import audio, character, level, lights
from games.turok3.layout import LAYOUT
from games.turok3.music import SCORE


def convert(source: Source, pack: Pack) -> None:
    fighter = character.add(pack)
    add_listing(pack, "rompack", LAYOUT.title, [fighter], n64music.add(pack, LAYOUT, SCORE, level.convert(source, pack)))


SEEDED = by_target({"spawns.json": spawns, "lights.json": lights.lights, "camera_tour.json": lights.camera})
HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "seeded": SEEDED, "clip-patch": clip_patch.apply}
PACKS = {"turok3": Converter("turok3", "6", "rompack", frozenset({LAYOUT.sha256}), load_n64, convert, HANDLERS)}
