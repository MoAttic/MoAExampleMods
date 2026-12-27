"""The second game: one pack with its character."""

from core import clip_patch, n64music
from core.catalog import Arena, add_listing
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from games.turok2 import audio, character
from games.turok2.layout import LAYOUT
from games.turok2.music import SCORE


def convert(source: Source, pack: Pack) -> None:
    arenas: list[Arena] = []
    add_listing(pack, "rompack", LAYOUT.title, [character.add(pack)], n64music.add(pack, LAYOUT, SCORE, arenas))


HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "clip-patch": clip_patch.apply}
PACKS = {"turok2": Converter("turok2", "5", "rompack", frozenset({LAYOUT.sha256}), load_n64, convert, HANDLERS)}
