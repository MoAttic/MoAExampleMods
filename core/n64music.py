"""Cartridge music: compact libultra sequences as MIDI files, and the bank of instruments that plays them.

It names no game. A caller gives the offsets of its image and which songs an arena plays. The game renders the MIDI file
with the bank itself, so nothing is mixed down here and nothing can clip on the way.
"""

import struct
from collections import Counter
from collections.abc import Callable, Iterable, Mapping, Sequence
from dataclasses import dataclass, replace
from itertools import chain
from typing import Any

from core import SourceError
from core.catalog import Arena, Layout, Track
from core.image import Source
from core.n64audio import Control, rows
from core.pack import Pack
from core.sets import members, plain, spans

SLOTS, HEAD = 16, 68  # a compact sequence starts with 16 track offsets and the ticks of a quarter note
COPY = 0xFE  # the byte that starts a run of earlier bytes
MARK, LOOP = b"MWSQ", 0x2D  # the mark of a loop, which the player of the game follows inside a track
PERCUSSION = 0xFFFF  # the instrument number of the drum set
BANK_VERSION = 3
DRUMS = 9
SILENT = 0xFF  # the song byte of a region that names none
RATE = 22050  # what each cartridge hands its synthesizer. No program reads the 44100 that the bank itself holds


@dataclass(frozen=True)
class Event:
    tick: int
    data: bytes  # of the MIDI file, without its time


@dataclass(frozen=True)
class Song:
    number: int
    data: bytes  # the compact sequence
    gain: float
    fade_ms: int
    source: dict[str, Any]


class _Reader:
    """The bytes of one track as the player of the cartridge reads them, with the copied runs filled in."""

    def __init__(self, data: bytes, start: int, end: int) -> None:
        self.data, self.start, self.at, self.end = data, start, start, end
        self.copy, self.left = 0, 0

    def raw(self) -> int:
        if self.at >= self.end:
            raise SourceError("a track of a song ends inside an event")
        self.at += 1
        return self.data[self.at - 1]

    def byte(self) -> int:
        if not self.left:
            marker = self.at
            if (value := self.raw()) != COPY or (high := self.raw()) == COPY:
                return value
            distance, self.left = high << 8 | self.raw(), self.raw()
            self.copy = marker - distance
            if self.copy < HEAD or not 0 < self.left <= distance:
                raise SourceError("a track of a song copies bytes that it does not have")
        self.left -= 1
        self.copy += 1
        return self.data[self.copy - 1]

    def number(self) -> int:
        value = 0
        for _ in range(4):
            byte = self.byte()
            value = value << 7 | byte & 127
            if byte < 128:
                return value
        raise SourceError("a track of a song holds a number of more than four bytes")

    def low(self) -> int:
        if (value := self.byte()) > 127:
            raise SourceError("a track of a song holds an event with a wrong byte")
        return value


def _quantity(value: int) -> bytes:
    out = [value & 127]
    while value := value >> 7:
        out.append(value & 127 | 128)
    return bytes(reversed(out))


def _loop(events: list[Event], places: list[int | None], target: int, counts: bytes) -> bytes:
    """The mark that sends a track back to the event at the byte `target`: its tick and its place among those of that tick."""
    if target not in places:
        raise SourceError("a loop of a song starts inside an event")
    first = places.index(target)
    tick = events[first].tick
    skip = first - next(i for i, event in enumerate(events) if event.tick == tick)
    body = MARK + bytes([LOOP]) + counts + struct.pack(">IB", tick, skip)
    return b"\xff\x7f" + _quantity(len(body)) + body


def _track(data: bytes, start: int, end: int) -> list[tuple[int, int, bytes]]:
    """One track as MIDI events with their tick. The middle number sorts the end of a note before what starts there."""
    reader = _Reader(data, start, end)
    events: list[Event] = []
    places: list[int | None] = []  # where each event starts, None inside a copied run
    ends: list[tuple[int, int, bytes]] = []
    tick = status = 0
    while True:
        place = None if reader.left else reader.at
        tick += reader.number()
        first = reader.byte()
        if first == 0xFF:
            status, kind = 0, reader.byte()
            if kind == 0x2F:
                break
            if kind == 0x51:
                made = bytes([0xFF, 0x51, 3, reader.byte(), reader.byte(), reader.byte()])
            elif kind == 0x2E:  # the start of a loop, whose number no player needs
                reader.byte()
                if reader.byte() != 0xFF:
                    raise SourceError("a loop of a song has no start")
                made = b"\xff\x7f\x06" + MARK + bytes([kind, 0])
            elif kind == LOOP and not reader.left:
                counts = bytes([reader.raw(), reader.raw()])
                back = int.from_bytes(bytes(reader.raw() for _ in range(4)), "big")
                made = _loop(events, places, reader.at - back, counts)
            else:
                raise SourceError(f"a track of a song holds the unknown event {kind:#x}")
        else:
            if 0x80 <= first < 0xF0:
                status, first = first, reader.low()
            if not status or first > 127:
                raise SourceError("a track of a song holds an event with no kind")
            made = bytes([status, first]) if status >> 4 in (0xC, 0xD) else bytes([status, first, reader.low()])
            if status >> 4 == 9:
                ends.append((tick + reader.number(), 0, bytes([0x80 | status & 15, first, 64])))
        events.append(Event(tick, made))
        places.append(place)
    return sorted([(event.tick, 1, event.data) for event in events] + ends, key=lambda row: row[:2])


def _tracks(data: bytes) -> tuple[int, list[list[tuple[int, int, bytes]]]]:
    if len(data) < HEAD:
        raise SourceError("the bytes are too short for a song")
    *offsets, division = struct.unpack_from(f">{SLOTS + 1}I", data)
    used = sorted({offset for offset in offsets if offset})
    if not used or used[0] < HEAD or used[-1] >= len(data) or not 0 < division < 0x8000:
        raise SourceError("the bytes are no compact song")
    after = dict(zip(used, [*used[1:], len(data)], strict=True))
    return division, [_track(data, offset, after[offset]) for offset in offsets if offset]


def midi(data: bytes) -> bytes:
    """A compact sequence as a MIDI file of format 1, one track for each of its own."""
    division, tracks = _tracks(data)
    out = b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), division)
    for events in tracks:
        body, last = b"", 0
        for tick, _, event in events:
            body += _quantity(tick - last) + event
            last = tick
        body += b"\0\xff\x2f\0"
        out += b"MTrk" + struct.pack(">I", len(body)) + body
    return out


def played(data: bytes) -> set[tuple[int, int]]:
    """The programs that sound in a song, each with its channel. A channel starts on program 0."""
    found = set()
    program = [0] * 16
    _, tracks = _tracks(data)
    for _, _, event in sorted((row for track in tracks for row in track), key=lambda row: row[:2]):
        if event[0] >> 4 == 0xC:
            program[event[0] & 15] = event[1]
        elif event[0] >> 4 == 9 and event[2]:
            found.add((event[0] & 15, program[event[0] & 15]))
    return found


class Instruments(Control):
    """The first bank of a control file with every instrument that its songs play."""

    def __init__(self, data: bytes, ctl: int, base: int, samples: int) -> None:
        super().__init__(data, ctl, base, samples)
        self.rate = RATE
        drums, *others = struct.unpack_from(f">{1 + self.instruments}I", data, self.bank + 8)
        self.table = {**dict(enumerate(others)), PERCUSSION: drums}

    def records(self, number: int) -> list[tuple[bytes, int]]:
        """The sound records of an instrument in the form that the game reads, each with its wave table."""
        if not self.table.get(number):
            raise SourceError(f"the bank holds no instrument {number}")
        head = self.at(self.table[number])
        volume, pan, bend, count = struct.unpack_from(">BB10xhH", self.data, head)
        out = []
        for pointer in struct.unpack_from(f">{count}I", self.data, head + 16):
            envelope, keys, wave, sound_pan, level = struct.unpack_from(">IIIBB", self.data, self.at(pointer))
            times = struct.unpack_from(">3i2B", self.data, self.at(envelope))
            zone = self.data[self.at(keys) : self.at(keys) + 6]
            at = self.at(wave)
            sound = self.wave(at)
            sample = sound.start - self.samples
            first, end = sound.loop or (0, 0)
            row = struct.pack("<II", number, sample) + zone + bytes([sound_pan, level])
            row += struct.pack("<3i2B2x", *times) + struct.pack("<3I", first, end, sound.repeats)
            out.append((row + struct.pack("<BBH", volume, pan, bend if bend > 0 else 200), at))
        return out

    def numbers(self, songs: Iterable[Song]) -> list[int]:
        """The instruments that the songs play. The drum channel plays the drum set of a bank that has one."""
        used = {PERCUSSION if channel == DRUMS and self.table[PERCUSSION] else program
                for song in songs for channel, program in played(song.data)}
        return sorted(number for number in used if self.table.get(number))


def table_songs(source: Source, start: int) -> list[Song]:
    """The songs of a sound data file at `start`: their numbers, then for each one a header and the sequence.

    The header holds the volume in percent and, as the upper half of a float, the seconds of its fade.
    """
    data = source.data
    top = spans(data, start)
    if len(top) != 2:
        raise SourceError(f"{start:#x} holds no sound data file")
    keys, body = spans(data, top[1][0])
    numbers = [int.from_bytes(row, "big") for row in rows(data[keys[0] : keys[1]], 4)]
    found = spans(data, body[0])
    if len(found) != 2 * len(numbers):
        raise SourceError("the song numbers and the songs do not match")
    out = []
    for number, head, sequence in zip(numbers, found[::2], found[1::2], strict=True):
        percent, half = struct.unpack_from(">IH", data, head[0])
        seconds = struct.unpack(">f", struct.pack(">Hxx", half))[0]
        if struct.unpack_from(">I", data, sequence[0])[0] != HEAD:
            continue  # speech, which is packed in a form of its own
        if percent > 100 or not 0 <= seconds <= 600:
            raise SourceError(f"the song {number} has no volume or no fade")
        out.append(Song(number, data[sequence[0] : sequence[1]], round((percent / 100) ** 2, 4), round(1000 * seconds),
                        source.span(head[0], sequence[1], index=number)))
    return out


@dataclass(frozen=True)
class Score:
    """One data row for the music of a cartridge."""

    bank: tuple[int, int, int]  # offsets of the control file, the base of its pointers and the samples
    songs: Callable[[Source], list[Song]]
    region: int  # the byte of a region row that names its song
    levels: Mapping[str, Sequence[int]]  # the level archives that each arena stands for


def level_song(source: Source, layout: Layout, archive: int, at: int) -> int:
    """The song of a level: the one that most of its regions name in their byte `at`."""
    found = layout.bank(source, "levels")
    if not 0 <= archive < len(found):
        raise SourceError(f"{layout.pack} holds no level {archive}")
    start, end = found[archive]
    raw = plain(members(members(source.data[start:end])[1])[0])
    stride, count = struct.unpack_from(">2I", raw)
    if at >= stride or 8 + stride * count > len(raw):
        raise SourceError(f"level {archive} of {layout.pack} holds no regions")
    names = Counter(raw[8 + at * count : 8 + (at + 1) * count])  # a table in planes holds the byte of all rows in a run
    del names[SILENT]
    if not names:
        raise SourceError(f"no region of level {archive} of {layout.pack} names a song")
    return max(sorted(names), key=names.__getitem__)


def add(pack: Pack, layout: Layout, score: Score, arenas: Sequence[Arena]) -> list[Arena]:
    """The arenas with the songs of the levels that they stand for. The songs and their instruments go into the pack."""
    if absent := {arena.id for arena in arenas} - set(score.levels):
        raise SourceError(f"the music of {layout.pack} names no levels for the arenas {sorted(absent)}")
    if not arenas:
        return []
    wanted = {arena.id: sorted({level_song(pack.source, layout, archive, score.region) for archive in score.levels[arena.id]})
              for arena in arenas}
    known = {song.number: song for song in score.songs(pack.source)}
    numbers = sorted(set(chain.from_iterable(wanted.values())))
    if unknown := set(numbers) - set(known):
        raise SourceError(f"{layout.pack} holds no song {sorted(unknown)}")
    songs = [known[number] for number in numbers]
    tracks = {}
    for song in songs:
        path = f"music/{pack.id}/{song.number:04d}.mid"
        pack.add(path, midi(song.data), [song.source])
        tracks[song.number] = Track(path, song.gain, song.fade_ms)
    _add_bank(pack, Instruments(pack.source.data, *score.bank), songs)
    return [replace(arena, music=tuple(tracks[number] for number in wanted[arena.id])) for arena in arenas]


def _add_bank(pack: Pack, bank: Instruments, songs: Sequence[Song]) -> None:
    records = [record for number in bank.numbers(songs) for record in bank.records(number)]
    head = b"MWIB" + struct.pack("<3I", BANK_VERSION, bank.instruments, len(records))
    pack.add(f"data/{pack.id}/music.bin", head + b"".join(row for row, _ in records),
             [pack.source.span(bank.ctl, bank.bank + 12 + 4 * bank.instruments)])
    for at in sorted({at for _, at in records}):
        sound = bank.wave(at)
        path = f"audio/{pack.id}/music/{sound.start - bank.samples:08x}.wav"
        if path not in pack.files:  # two wave tables may share their samples
            pack.add(path, bank.wav(sound), [pack.source.span(sound.start, sound.start + sound.length)])
