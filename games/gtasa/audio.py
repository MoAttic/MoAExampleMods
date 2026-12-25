"""The sound banks of the disc, and the handler of the cue catalogs.

`BANKLKUP.DAT` gives each bank its pak, offset and data size, and `PAKFILES.DAT` the names of the paks. A bank is a
header of up to 400 sounds (offset, loop, rate) and then ADPCM data. A catalog names a sound of the bank set `sfx` by
`bank * 1000 + sound`, counted from 0. Each pak ships twice and the first copy is read.
"""

import io
import struct
import wave
from dataclasses import dataclass

from core import SourceError
from core.disc.iso9660 import Iso
from core.n64audio import Voice
from core.ps2 import adpcm

HEADER, SLOTS, NAME = 4804, 400, 52


@dataclass(frozen=True)
class Sound:
    file: str
    entry: str
    start: int  # byte of the pak
    length: int
    rate: int
    data: bytes

    @property
    def loop(self) -> tuple[int, int] | None:
        decoded = adpcm.decode(self.data)
        return None if decoded.loop_start is None else (decoded.loop_start, len(decoded.pcm) // 2)


class Banks:
    """The sounds of the disc by number, in the form that the cue handler reads."""

    def __init__(self, iso: Iso) -> None:
        self.iso = iso
        names = iso.read("AUDIO/CONFIG/PAKFILES.DAT")
        self.paks = [names[at : at + NAME].split(b"\0")[0].decode("ascii") for at in range(0, len(names), NAME)]
        lookup = iso.read("AUDIO/CONFIG/BANKLKUP.DAT")
        if len(lookup) % 12:
            raise SourceError("the bank lookup is no whole number of records")
        self.banks = list(struct.iter_unpack("<B3xII", lookup))
        self.made: dict[int, Sound] = {}

    def sound(self, number: int) -> Sound:
        if number in self.made:
            return self.made[number]
        bank, slot = divmod(number, 1000)
        if not 0 <= bank < len(self.banks) or self.banks[bank][0] >= len(self.paks):
            raise SourceError(f"the disc has no sound bank {bank}")
        pak, offset, size = self.banks[bank]
        path = f"AUDIO/SFX/{self.paks[pak]}01.PAK"
        head = self.iso.read(path, offset, offset + HEADER)
        count = struct.unpack_from("<H", head)[0]
        if count > SLOTS or slot >= count:
            raise SourceError(f"bank {bank} has {count} sounds and no sound {slot}")
        start, _, rate = struct.unpack_from("<IIH", head, 4 + 12 * slot)
        end = struct.unpack_from("<I", head, 4 + 12 * (slot + 1))[0] if slot + 1 < count else size
        if not rate or not 0 <= start < end <= size:
            raise SourceError(f"sound {slot} of bank {bank} has a range or rate that does not fit its bank")
        first = offset + HEADER
        data = self.iso.read(path, first + start, first + end)
        self.made[number] = Sound(path, f"bank{bank}/{slot}", first + start, end - start, rate, data)
        return self.made[number]

    def voices(self, number: int) -> list[Voice]:
        return [Voice(number, 0, 0, 0)]

    def empty(self, number: int) -> bool:
        return not adpcm.decode(self.sound(number).data).pcm

    def wav(self, sound: Sound) -> bytes:
        out = io.BytesIO()
        with wave.open(out, "wb") as file:
            file.setnchannels(1)
            file.setsampwidth(2)
            file.setframerate(sound.rate)
            file.writeframes(adpcm.decode(sound.data).pcm)
        return out.getvalue()
