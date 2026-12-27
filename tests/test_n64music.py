"""Cartridge songs, their instruments and the music of an arena, on bytes built in code."""

import io
import json
import struct
import unittest
import wave
from collections.abc import Sequence
from typing import Any

from core import SourceError, n64music
from core.catalog import Arena, Layout, Track, add_listing, require_listing
from core.image import Source
from core.n64music import Instruments, Score, Song, midi, played, table_songs
from core.pack import Pack
from games import turok1, turok3
from tests.made import make_set, source

FRAMES = b"\x00\x12\x34\x56\x78\x9a\xbc\xde\xf0" * 2
MARK = b"\xff\x7f\x0cMWSQ\x2d"


def song(*tracks: bytes, division: int = 96) -> bytes:
    """A compact sequence of these tracks."""
    offsets, at = [], 68
    for track in tracks:
        offsets.append(at)
        at += len(track)
    return struct.pack(">17I", *offsets, *[0] * (16 - len(tracks)), division) + b"".join(tracks)


def tracks_of(data: bytes) -> list[bytes]:
    out, at = [], 14
    while at < len(data):
        size = struct.unpack_from(">I", data, at + 4)[0]
        out.append(data[at + 8 : at + 8 + size])
        at += 8 + size
    return out


def bank_image(repeats: int = 0xFFFFFFFF, drums: bool = False) -> bytes:
    """A control file at 0 with pointers from 0x100: two instruments of one sound each, and the samples at 0x300."""
    ctl = bytearray(0x300)
    ctl[:8] = b"B1\x00\x01" + struct.pack(">I", 0x110)
    struct.pack_into(">HxxIIII", ctl, 0x10, 2, 44100, 0x140 if drums else 0, 0x140, 0x160)
    for head, sound in ((0x40, 0x180), (0x60, 0x190)):
        struct.pack_into(">BB10xhHI", ctl, head, 100, 60, 0, 1, sound)
    struct.pack_into(">IIIBB", ctl, 0x80, 0x1A0, 0x1B0, 0x1C0, 64, 127)
    struct.pack_into(">IIIBB", ctl, 0x90, 0x1A0, 0x1B0, 0x1E0, 30, 90)
    struct.pack_into(">3i2B", ctl, 0xA0, 5, -1, 7, 127, 100)
    struct.pack_into(">5Bb", ctl, 0xB0, 0, 127, 10, 90, 60, -5)
    struct.pack_into(">IIB3xII", ctl, 0xC0, 0, 18, 0, 0x200, 0x240)
    struct.pack_into(">IIB3xII", ctl, 0xE0, 18, 18, 0, 0, 0x240)
    struct.pack_into(">III32x", ctl, 0x100, 0, 32, repeats)
    struct.pack_into(">ii32x", ctl, 0x140, 2, 1)
    return bytes(ctl) + bytes(18) + FRAMES


def level(songs: Sequence[int]) -> bytes:
    """A level archive whose regions name these songs in byte 2 of 4."""
    rows = [bytes([9, 9, number, 9]) for number in songs]
    planes = b"".join(bytes(column) for column in zip(*rows, strict=True))
    table = struct.pack(">2I", 4, len(rows)) + planes
    return make_set([bytes(8), make_set([table])])


NOTE = b"\x00\xc0\x01\x00\x90\x3c\x64\x60\x00\xff\x2f"
ROOT = 0x400


def cartridge(levels: Sequence[bytes]) -> tuple[Source, Layout]:
    image = bank_image().ljust(ROOT, b"\0") + make_set([make_set(list(levels))])
    made = Source(image, source().identity)
    return made, Layout("fix", "Fixture", made.identity["sha256"], ROOT, {"levels": 0}, True, {})


class Sequences(unittest.TestCase):
    def test_a_note_carries_its_length_and_ends_on_its_tick(self) -> None:
        data = midi(song(NOTE))
        self.assertEqual(data[:14], b"MThd" + struct.pack(">IHHH", 6, 1, 1, 96))
        self.assertEqual(tracks_of(data), [b"\x00\xc0\x01\x00\x90\x3c\x64\x60\x80\x3c\x40\x00\xff\x2f\x00"])

    def test_the_end_of_a_note_comes_before_the_next_one_of_its_tick(self) -> None:
        track = b"\x00\x90\x3c\x64\x10\x10\x3c\x50\x10\x00\xff\x2f"  # the second note uses the running status
        self.assertEqual(tracks_of(midi(song(track)))[0],
                         b"\x00\x90\x3c\x64\x10\x80\x3c\x40\x00\x90\x3c\x50\x10\x80\x3c\x40\x00\xff\x2f\x00")

    def test_a_copied_run_reads_as_the_bytes_it_names(self) -> None:
        plain = b"\x00\xb0\x07\x64\x00\xb0\x0a\x40"
        copied = plain + b"\xfe\x00\x08\x08\x00\xff\x2f"
        self.assertEqual(midi(song(copied)), midi(song(plain * 2 + b"\x00\xff\x2f")))
        for bad in (b"\xfe\x00\x40\x04", b"\xfe\x00\x08\x09", b"\xfe\x00\x08\x00"):
            with self.assertRaisesRegex(SourceError, "copies"):
                midi(song(plain + bad + b"\x00\xff\x2f"))

    def test_a_loop_names_its_event_by_tick_and_place(self) -> None:
        head = b"\x00\xff\x2e\x01\xff\x00\xb0\x07\x64\x05\xc0\x01\x00\xb0\x0a\x40"
        # back from the byte after the mark to the last event of the head
        loop = b"\x05\xff\x2d\xff\xff" + struct.pack(">I", 13)
        made = tracks_of(midi(song(head + loop + b"\x00\xff\x2f")))[0]
        self.assertIn(MARK + b"\xff\xff" + struct.pack(">IB", 5, 1), made)
        inside = b"\x05\xff\x2d\xff\xff" + struct.pack(">I", 12)
        with self.assertRaisesRegex(SourceError, "starts inside"):
            midi(song(head + inside + b"\x00\xff\x2f"))

    def test_bytes_that_are_no_song_are_refused(self) -> None:
        for bad in (b"", bytes(80), song(b""), song(NOTE[:-2]), song(NOTE, division=0), song(b"\x00\x3c\x64"),
                    song(b"\x00\xff\x01\x00")):
            with self.assertRaises(SourceError):
                midi(bad)

    def test_a_channel_starts_on_program_0(self) -> None:
        silent = b"\x00\xc2\x05\x00\xff\x2f"  # a program that no note plays
        self.assertEqual(played(song(NOTE, b"\x00\x99\x24\x64\x10\x00\xff\x2f", silent)), {(0, 1), (9, 0)})


class Banks(unittest.TestCase):
    def test_a_record_holds_every_number_of_the_bank(self) -> None:
        bank = Instruments(bank_image(), 0, 0x100, 0x300)
        [(row, at)] = bank.records(0)
        self.assertEqual(struct.unpack("<II6B2B3i2B2x3I2BH", row),
                         (0, 0, 0, 127, 10, 90, 60, 251, 64, 127, 5, -1, 7, 127, 100, 0, 32, 0xFFFFFFFF, 100, 60, 200))
        self.assertEqual(at, 0xC0)
        self.assertEqual(struct.unpack_from("<2I", bank.records(1)[0][0]), (1, 18))
        counted = Instruments(bank_image(3), 0, 0x100, 0x300).records(0)[0][0]
        self.assertEqual(struct.unpack_from("<3I", counted, 32), (0, 32, 3))

    def test_a_sample_plays_at_the_rate_of_the_cartridge_and_not_of_the_bank(self) -> None:
        bank = Instruments(bank_image(), 0, 0x100, 0x300)
        with wave.open(io.BytesIO(bank.wav(bank.wave(0xE0)))) as file:
            self.assertEqual((file.getframerate(), file.getnchannels(), file.getnframes()), (22050, 1, 32))

    def test_channel_10_plays_the_drums_of_a_bank_that_has_them(self) -> None:
        drums = Song(1, song(b"\x00\x99\x24\x64\x10\x00\xff\x2f"), 1, 0, {})
        self.assertEqual(Instruments(bank_image(), 0, 0x100, 0x300).numbers([drums]), [0])
        self.assertEqual(Instruments(bank_image(drums=True), 0, 0x100, 0x300).numbers([drums]), [0xFFFF])

    def test_the_song_table_gives_volume_and_fade_and_skips_speech(self) -> None:
        numbers = struct.pack(">5I", 4, 3, 1, 7, 9)
        head = struct.pack(">IHH", 50, 0x3FC0, 0)
        table = make_set([bytes(8), make_set([numbers, make_set([head, song(NOTE), head, bytes(80), head, song(NOTE)])])])
        made = Source(table, source().identity)
        self.assertEqual([(s.number, s.gain, s.fade_ms) for s in table_songs(made, 0)], [(1, 0.25, 1500), (9, 0.25, 1500)])


class Arenas(unittest.TestCase):
    def add(self, levels: Sequence[bytes], stands: dict[str, Sequence[int]], *ids: str) -> tuple[Pack, list[Arena]]:
        made, layout = cartridge(levels)
        songs = [Song(n, song(NOTE), 0.5, 1000, made.span(0, 4)) for n in (3, 5, 8)]
        pack = Pack("fix", made, "test", "1")
        score = Score((0, 0x100, 0x300), lambda _: songs, 2, stands)
        return pack, n64music.add(pack, layout, score, [Arena(i, i, f"levels/fix/{i}/level.json") for i in ids])

    def test_an_arena_gets_the_song_of_each_level_it_stands_for(self) -> None:
        levels = [level([5, 5, 3]), level([3]), level([5]), level([255, 8])]
        pack, [one, many] = self.add(levels, {"one": (3,), "many": range(3)}, "one", "many")
        self.assertEqual(one.music, (Track("music/fix/0008.mid", 0.5, 1000),))
        self.assertEqual([track.path for track in many.music], ["music/fix/0003.mid", "music/fix/0005.mid"])
        self.assertEqual(sorted(pack.files), ["audio/fix/music/00000012.wav", "data/fix/music.bin", "music/fix/0003.mid",
                                              "music/fix/0005.mid", "music/fix/0008.mid"])
        self.assertEqual(struct.unpack_from("<4s3I", pack.files["data/fix/music.bin"]), (b"MWIB", 3, 2, 1))
        self.assertEqual(len(pack.files["data/fix/music.bin"]), 16 + 48)

    def test_a_level_or_a_song_that_is_not_there_is_refused(self) -> None:
        for levels, stands, why in (([level([5])], {}, "names no levels"), ([level([5])], {"one": (1,)}, "holds no level 1"),
                                    ([level([255])], {"one": (0,)}, "names a song"), ([level([4])], {"one": (0,)}, "no song")):
            with self.assertRaisesRegex(SourceError, why):
                self.add(levels, stands, "one")

    def test_each_arena_of_a_game_stands_for_levels(self) -> None:
        self.assertEqual(set(turok1.SCORE.levels), {name for name, _ in turok1.level.ARENAS})
        self.assertEqual(set(turok3.SCORE.levels), {turok3.level.ARENA})

    def test_a_pack_with_no_arena_gets_no_music(self) -> None:
        pack, arenas = self.add([level([5])], {"one": (0,)})
        self.assertEqual((arenas, pack.files), ([], {}))

    def test_the_listing_names_the_tracks_and_needs_their_files(self) -> None:
        pack, arenas = self.add([level([5])], {"one": (0,)}, "one")
        path = "levels/fix/one/level.json"
        pack.files[path], pack.sources[path] = b"{}", [pack.source.span(0, 4)]
        add_listing(pack, "rompack", "Fixture", [], arenas)
        listing: Any = json.loads(pack.files["data/fix/pack.json"])
        self.assertEqual(listing["arenas"][0]["music"], [{"path": "music/fix/0005.mid", "gain": 0.5, "fade_ms": 1000}])
        require_listing(pack)
        for path in ("music/fix/0005.mid", "data/fix/music.bin"):
            kept = pack.files.pop(path)
            with self.assertRaisesRegex(SourceError, "the music of one needs"):
                require_listing(pack)
            pack.files[path] = kept


if __name__ == "__main__":
    unittest.main()
