"""Music of the first game. Offsets hold for the cartridge NTUP revision 1 only.

The songs are the members of slot 9, and slot 10 holds their numbers. A song has no header, so its volume is not known from
the cartridge. The gain here puts it at the loudness of the songs of the two later games, which do have one.
"""

from core.image import Source
from core.n64audio import rows
from core.n64music import Score, Song
from core.sets import plain, spans
from games.turok1.layout import LAYOUT

SONGS, NUMBERS = 9, 10  # slots of the root set
GAIN, FADE_MS = 0.4, 1000


def songs(source: Source) -> list[Song]:
    slots = spans(source.data, LAYOUT.root)
    numbers = [int.from_bytes(row, "big") for row in rows(source.data[slots[NUMBERS][0] : slots[NUMBERS][1]], 4)]
    found = spans(source.data, slots[SONGS][0])
    return [Song(number, plain(source.data[a:b]), GAIN, FADE_MS, source.span(a, b, slot=SONGS, index=index))
            for index, (number, (a, b)) in enumerate(zip(numbers, found, strict=True))]


# Both arenas are cut from the first archive of Level 1.
SCORE = Score((0x626DD0, 0, 0x628350), songs, 0x44, {"l01": (4,), "l01-pools": (4,)})
