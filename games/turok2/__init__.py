"""The second game: one pack with its character."""

from core import clip_patch
from core.catalog import add_listing
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from games.turok2 import audio, character
from games.turok2.layout import LAYOUT


def convert(source: Source, pack: Pack) -> None:
    add_listing(pack, "rompack", LAYOUT.title, [character.add(pack)], [])


HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "clip-patch": clip_patch.apply}
PACKS = {"turok2": Converter("turok2", "3", "rompack", frozenset({LAYOUT.sha256}), load_n64, convert, HANDLERS)}
