"""Sound of the first game. `HANDLERS` applies its cue catalogs. Offsets hold for the cartridge NTUP revision 1 only.

A sound number is a key of cart slot 5: a set of a key table and, for each key, a table of 32 byte layers. A layer starts
with the sound of the bank and holds its pitch at byte 20, in cents, as the upper half of a float. Only the first layer is
played here. The random pitch of this game is not decoded, so its swing is 0.

Clip events (chunk 6, 20 bytes, in byte planes) carry an event number in their second halfword. It is not proven to be a
sound key, although many numbers are also keys of slot 5. The switch at 0x8006bd28 picks a handler for the number: some
play fixed keys, others spawn a particle effect. A cue therefore names a key that the code is seen to play.
"""

import struct

from core import SourceError
from core.image import Source
from core.n64audio import Bank, Voice, cue_handler, rows
from core.sets import members, spans

ROOT, SOUNDS = 0x1F00, 5
CTL, BASE, SAMPLES = 0x667230, 0, 0x672500


def keys(source: Source) -> dict[int, bytes]:
    """The layer table of every sound key."""
    start, end = spans(source.data, ROOT)[SOUNDS]
    numbers, records = members(source.data[start:end])
    found = [int.from_bytes(row, "big") for row in rows(numbers, 4)]
    return dict(zip(found, members(records), strict=True))


def open_bank(source: Source) -> tuple[Bank, "Voices"]:
    return Bank(source.data, CTL, BASE, SAMPLES), Voices(keys(source))


class Voices:
    def __init__(self, table: dict[int, bytes]) -> None:
        self.table = table

    def __call__(self, key: int) -> list[Voice]:
        if key not in self.table:
            raise SourceError(f"slot 5 holds no sound key {key}")
        layers = rows(self.table[key], 32)
        if not layers:
            return []
        cents = round(struct.unpack(">f", layers[0][20:22] + bytes(2))[0])
        return [Voice(int.from_bytes(layers[0][:2], "big"), cents, 0, 0)]


HANDLERS = {"cues": cue_handler(open_bank)}
