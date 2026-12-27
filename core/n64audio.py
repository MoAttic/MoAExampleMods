"""Cartridge sound: libultra `B1` banks with VADPCM samples, effect tables, WAV files and the cue overlay handler.

It names no game. A caller gives the offsets of its image and says how a sound number becomes voices.

A bank used for effects holds one instrument. A sound number indexes the sounds of that instrument in the order of their
records in the control file. Pointers in a control file count from a base that the caller gives.
"""

import io
import json
import struct
import wave
from collections.abc import Callable
from dataclasses import dataclass
from typing import Any

from core import SourceError
from core.files import json_bytes
from core.image import Source
from core.pack import Handler, Pack
from core.schema import check, load
from core.sets import members, plain, spans, table

FRAME, SAMPLES = 9, 16
FALLOFFS = ("steep", "square", "plain", "none", "silent")
CUES = {
    "character": ("footstep", "jump", "land", "shoot", "pain", "death", "gib", "idle", "select", "swim", "splash"),
    "level": ("ambient", "water", "door", "lift", "portal", "pickup", "hazard"),
}


@dataclass(frozen=True)
class Voice:
    """One way to play a sound number: the sound of the bank and its pitch in cents, with the random swing."""

    number: int
    cents: int
    swing_base: int
    swing_reach: int


@dataclass(frozen=True)
class Sound:
    start: int  # of the sample frames in the image
    length: int
    rate: int
    order: int
    book: tuple[int, ...]
    loop: tuple[int, int] | None
    state: tuple[int, ...]  # the decoder state that the bank stores for the loop
    repeats: int = 0  # how often the loop runs, 0xffffffff for without end


def vadpcm(data: bytes, order: int, book: tuple[int, ...]) -> list[int]:
    """Decodes frames of 9 bytes into 16 samples each. `book` holds `order` rows of 8 numbers for each predictor."""
    if order != 2 or len(data) % FRAME:
        raise SourceError(f"order {order} and {len(data)} bytes are no VADPCM stream of order 2")
    out = [0] * SAMPLES
    for at in range(0, len(data), FRAME):
        scale, predictor = data[at] >> 4, data[at] & 15
        if (predictor + 1) * 16 > len(book):
            raise SourceError(f"a frame names predictor {predictor}, which the book does not hold")
        first, second = book[predictor * 16 : predictor * 16 + 8], book[predictor * 16 + 8 : predictor * 16 + 16]
        steps = [(n - 16 if n > 7 else n) << scale for byte in data[at + 1 : at + FRAME] for n in (byte >> 4, byte & 15)]
        for half in (steps[:8], steps[8:]):
            older, newer = out[-2], out[-1]
            for i in range(8):
                total = (half[i] << 11) + first[i] * older + second[i] * newer
                total += sum(second[i - k - 1] * half[k] for k in range(i))
                out.append(max(-32768, min(32767, total >> 11)))
    return out[SAMPLES:]


class Control:
    """A bank file with one bank: the control file at `ctl` and its sample file at `samples`."""

    def __init__(self, data: bytes, ctl: int, base: int, samples: int) -> None:
        self.data, self.ctl, self.base, self.samples = data, ctl, base, samples
        magic, banks = struct.unpack_from(">2sxB", data, ctl)
        if magic != b"B1" or banks != 1:
            raise SourceError(f"{ctl:#x} is no bank file with one bank")
        self.bank = self.at(struct.unpack_from(">I", data, ctl + 4)[0])
        self.instruments, self.rate = struct.unpack_from(">HxxI", data, self.bank)

    def at(self, pointer: int) -> int:
        offset = self.ctl + pointer - self.base
        if not self.ctl <= offset < len(self.data):
            raise SourceError(f"the pointer {pointer:#x} leaves the control file")
        return offset

    def wave(self, table_at: int) -> Sound:
        """The sound of the wave table at an offset of the image."""
        start, length, kind, loop_at, book_at = struct.unpack_from(">IIB3xII", self.data, table_at)
        if kind != 0:
            raise SourceError(f"the wave table at {table_at:#x} is not VADPCM")
        order, predictors = struct.unpack_from(">ii", self.data, self.at(book_at))
        book = struct.unpack_from(f">{order * predictors * 8}h", self.data, self.at(book_at) + 8)
        loop: tuple[int, int] | None = None
        state: tuple[int, ...] = ()
        repeats = 0
        if loop_at:
            first, end, repeats = struct.unpack_from(">III", self.data, self.at(loop_at))
            state = struct.unpack_from(">16h", self.data, self.at(loop_at) + 12)
            loop = (first, end) if repeats else None
        length -= length % FRAME
        start += self.samples
        if not length or start + length > len(self.data) or (loop and not loop[0] < loop[1] <= length // FRAME * SAMPLES):
            raise SourceError(f"the sound of the wave table at {table_at:#x} or its loop leaves its samples")
        return Sound(start, length, self.rate, order, book, loop, state, repeats)

    def wav(self, sound: Sound) -> bytes:
        """The sound as a 16 bit mono WAV file at the rate of the bank."""
        samples = vadpcm(self.data[sound.start : sound.start + sound.length], sound.order, sound.book)
        if sound.loop:
            # The stored state is the 16 samples before the first frame boundary after the loop start. Encoders round by one.
            end = (sound.loop[0] // SAMPLES + 1) * SAMPLES
            decoded = samples[end - SAMPLES : end]
            if len(decoded) != SAMPLES or any(abs(a - b) > 1 for a, b in zip(decoded, sound.state, strict=True)):
                raise SourceError(f"the samples at {sound.start:#x} do not hold the loop state of their bank")
        out = io.BytesIO()
        with wave.open(out, "wb") as file:
            file.setnchannels(1)
            file.setsampwidth(2)
            file.setframerate(sound.rate)
            file.writeframes(struct.pack(f"<{len(samples)}h", *samples))
        return out.getvalue()


class Bank(Control):
    """The one instrument of an effect bank."""

    def __init__(self, data: bytes, ctl: int, base: int, samples: int) -> None:
        super().__init__(data, ctl, base, samples)
        if self.instruments != 1:
            raise SourceError(f"{ctl:#x} is no bank file with one instrument")
        instrument = self.at(struct.unpack_from(">I", data, self.bank + 12)[0])
        count = struct.unpack_from(">H", data, instrument + 14)[0]
        self.sounds = sorted(struct.unpack_from(f">{count}I", data, instrument + 16))

    def wave_table(self, number: int) -> int:
        if not 0 <= number < len(self.sounds):
            raise SourceError(f"the bank holds no sound {number}")
        record = self.at(self.sounds[number])
        return self.at(struct.unpack_from(">I", self.data, record + 8)[0])

    def empty(self, number: int) -> bool:
        """A slot of no sample bytes. It plays nothing."""
        return bool(struct.unpack_from(">I", self.data, self.wave_table(number) + 4)[0] == 0)

    def sound(self, number: int) -> Sound:
        return self.wave(self.wave_table(number))


def rows(raw: bytes, stride: int) -> list[bytes]:
    """The rows of a plain table. A table of no rows is eight zero bytes."""
    raw = plain(raw)
    return [] if raw == bytes(8) else table(raw, stride, planes=False)


class Effects:
    """The effect tables of a sound data file at `start`: sorted numbers, and for each one a set of layers.

    One number may hold several variants. Each variant gives the voice of its first layer. A variant with no layer is silent.
    """

    def __init__(self, data: bytes, start: int) -> None:
        top = spans(data, start)
        parts = spans(data, top[0][0]) if len(top) == 2 else []
        if len(parts) != 6:
            raise SourceError(f"{start:#x} holds no effect tables")
        cut = [data[a:b] for a, b in parts]
        self.numbers = [int.from_bytes(row, "big") for row in rows(cut[0], 4)]
        self.variants = members(cut[2])
        self.pitches = rows(cut[4], 12)
        if len(self.numbers) != len(self.variants) or self.numbers != sorted(self.numbers):
            raise SourceError("the effect numbers and variants do not match")

    def voices(self, key: int) -> list[Voice]:
        out = []
        for number, variant in zip(self.numbers, self.variants, strict=True):
            if number != key:
                continue
            layers = rows(members(variant)[1], 24)
            if not layers:
                continue
            sound, preset, cents, base, reach = struct.unpack_from(">H8xh4x3h", layers[0])
            if preset != -1:
                if not 0 <= preset < len(self.pitches):
                    raise SourceError(f"effect {key} names no pitch preset {preset}")
                cents = round(struct.unpack(">f", self.pitches[preset][:2] + bytes(2))[0])
            out.append(Voice(sound, cents, base, reach))
        return out


def cue_rows(catalog: Any, source: Source) -> list[dict[str, Any]]:
    """Checks a catalog against its schema, its source and the cue list of its owner. Returns its cue entries."""
    check(catalog, load("cues"), "catalog")
    owner, entries, missing = catalog["owner"], catalog["cues"], catalog["missing"]
    if catalog["source_sha256"] != source.identity["sha256"]:
        raise SourceError(f"the catalog of {owner['id']} was made for another source")
    used = {entry["cue"] for entry in entries}
    if used & set(missing) or len(set(missing)) != len(missing) or used | set(missing) != set(CUES[owner["kind"]]):
        raise SourceError(f"the catalog of {owner['id']} does not name each {owner['kind']} cue once")
    out: list[dict[str, Any]] = entries
    return out


def cue_handler(open_bank: Callable[[Source], tuple[Bank, Callable[[int], list[Voice]]]]) -> Handler:
    """The handler of the overlay kind `cues`: it decodes the named sounds and adds their rows to the cue table.

    The table also names the owner with its missing cues, so the game can tell a cue without a sound from a forgotten one.
    """

    def handle(pack: Pack, entry: dict[str, Any], data: bytes) -> None:
        catalog = json.loads(data)
        entries = cue_rows(catalog, pack.source)
        bank, voices = open_bank(pack.source)
        path = f"data/{pack.id}/cue-table.json"
        if entry["to"] != path:
            raise SourceError(f"a cue catalog of {pack.id} goes to {path}")
        made = json.loads(pack.files[path]) if path in pack.files else {"owners": [], "cues": []}
        owner, owners, cues = catalog["owner"], made["owners"], made["cues"]
        if any(known["owner"] == owner for known in owners):
            raise SourceError(f"two catalogs for {owner['id']}")
        owners.append({"owner": owner, "missing": catalog["missing"]})
        for cue in entries:
            key = cue["source"]["key"]
            if cue["source"]["bank"] != "sfx" or type(key) is not int:
                raise SourceError(f"{owner['id']}: {cue['source']} is no sound number")
            found = [voice for voice in voices(key) if not bank.empty(voice.number)]
            if not found:
                raise SourceError(f"{owner['id']}: the sound number {key} plays nothing")
            for voice in found:
                sound = bank.sound(voice.number)
                audio = f"audio/{pack.id}/{voice.number:04d}.wav"
                if audio not in pack.files:
                    span = pack.source.span(sound.start, sound.start + sound.length, index=voice.number)
                    pack.add(audio, bank.wav(sound), [span])
                row: dict[str, Any] = {name: cue[name] for name in ("cue", "pick", "gain", "tag") if name in cue}
                row |= {"owner": owner, "path": audio, "falloff": FALLOFFS.index(cue["falloff"])}
                row |= {"loop": sound.loop is not None, "cents": voice.cents}
                row |= {"loop_start": sound.loop[0] if sound.loop else 0, "loop_end": sound.loop[1] if sound.loop else 0}
                row |= {"swing_base": voice.swing_base, "swing_reach": voice.swing_reach}
                cues.append(row)
        catalogs = pack.sources[path] if pack.files.pop(path, None) else []
        catalogs = [*catalogs, {"overlay": f"overlays/{pack.id}/{entry['file']}"}]
        table_of = {"schema": "motech.cues/1", "pack": pack.id, "owners": owners, "cues": cues}
        pack.add(path, json_bytes(table_of), catalogs)

    return handle
