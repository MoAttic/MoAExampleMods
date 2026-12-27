"""The first game: one pack, `turok1`, with the arenas of Level 1 and the player character."""

from bake.seeded import apply as spawns
from core import clip_patch, n64music
from core.catalog import add_listing
from core.image import Source, load_n64
from core.pack import Converter, Handler, Pack
from core.seeded import by_target
from games.turok1 import audio, character, level, lights
from games.turok1.layout import LAYOUT
from games.turok1.music import SCORE


def convert(source: Source, pack: Pack) -> None:
    arenas = n64music.add(pack, LAYOUT, SCORE, level.convert(source, pack))
    add_listing(pack, "rompack", LAYOUT.title, [character.add(pack)], arenas)


SEEDED = by_target({"lights.json": lights.lights, "camera_tour.json": lights.camera, "spawns.json": spawns})
HANDLERS: dict[str, Handler] = {**audio.HANDLERS, "seeded": SEEDED, "clip-patch": clip_patch.apply}
PACKS = {level.PACK_ID: Converter(level.PACK_ID, "4", "rompack", level.SOURCES, load_n64, convert, HANDLERS)}
