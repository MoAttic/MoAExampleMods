"""Sound of the second game. `HANDLERS` applies its cue catalogs. Offsets hold for the cartridge NT2X revision 0 only.

A sound number is a key of the effect tables of the sound data file. Its layers name sounds of the one instrument of the
second bank, and that is the table between the two numberings.
"""

from collections.abc import Callable

from core.image import Source
from core.n64audio import Bank, Effects, Voice, cue_handler

SOUND_FILE = 0xBE1814
CTL, BASE, SAMPLES = 0x1EAD0C, 0x48AD0C, 0x20F194


def open_bank(source: Source) -> tuple[Bank, Callable[[int], list[Voice]]]:
    return Bank(source.data, CTL, BASE, SAMPLES), Effects(source.data, SOUND_FILE).voices


HANDLERS = {"cues": cue_handler(open_bank)}
