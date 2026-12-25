"""Sound readers and the cue handler on banks built in code."""

import io
import json
import struct
import unittest
import wave
from collections.abc import Callable
from pathlib import Path
from typing import Any

from core import SourceError
from core.image import Source
from core.n64audio import CUES, Bank, Effects, Voice, cue_handler, vadpcm
from core.pack import Pack, read_overlays, sha256
from games.turok1.audio import Voices
from install import converters
from tests.made import make_set, source

OVERLAYS = Path(__file__).resolve().parent.parent / "overlays"
BOOK = (0,) * 16
# One frame of scale 0 and predictor 0: with an empty book each nibble is its own sample.
FRAME_DATA = b"\x00\x12\x34\x56\x78\x9a\xbc\xde\xf0"
DECODED = [1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1, 0]


def plain_table(stride: int, rows: list[bytes]) -> bytes:
    return struct.pack(">II", stride, len(rows)) + b"".join(rows) if rows else bytes(8)


def bank_image(loop: bool = False, state: int = 0) -> tuple[bytes, int]:
    """A control file at 0 with pointers from 0x100, one instrument of one sound, and its samples."""
    ctl = bytearray(0x200)
    ctl[:8] = b"B1\x00\x01" + struct.pack(">I", 0x110)
    struct.pack_into(">HBBIII", ctl, 0x10, 1, 0, 0, 22050, 0, 0x130)
    struct.pack_into(">H", ctl, 0x30 + 14, 1)
    struct.pack_into(">I", ctl, 0x30 + 16, 0x150)
    struct.pack_into(">III", ctl, 0x50, 0, 0, 0x160)
    struct.pack_into(">IIB3xII", ctl, 0x60, 0, len(FRAME_DATA) * 2, 0, 0x180 if loop else 0, 0x1C0)
    struct.pack_into(">III16h", ctl, 0x80, 0, 32, 1, *[state] * 16)
    struct.pack_into(">ii", ctl, 0xC0, 2, 1)
    return bytes(ctl) + FRAME_DATA * 2, len(ctl)


def effect_file(numbers: list[int], layers: list[bytes]) -> bytes:
    variants = [make_set([b"cue\0\0\0\0\0", plain_table(24, [row] if row else [])]) for row in layers]
    ids = plain_table(4, [struct.pack(">I", n) for n in numbers])
    pitches = plain_table(12, [struct.pack(">f", -700.0)[:2] + bytes(10)])
    effects = make_set([ids, ids, make_set(variants), bytes(8), pitches, bytes(8)])
    return make_set([effects, bytes(8)])


def layer(sound: int, preset: int = -1, cents: int = 0) -> bytes:
    return struct.pack(">H8xh4x3h2x", sound, preset, cents, -30, 30)


def catalog(cues: list[dict[str, object]], owner: str = "turok", sha: str | None = None) -> bytes:
    used = {c["cue"] for c in cues}
    return json.dumps({
        "schema": "modinstaller.cues/1", "owner": {"kind": "character", "id": owner},
        "source_sha256": sha or source().identity["sha256"], "cues": cues,
        "missing": [c for c in CUES["character"] if c not in used],
    }).encode()


def cue(name: str, key: int) -> dict[str, object]:
    return {"cue": name, "source": {"bank": "sfx", "key": key}, "gain": 0.5, "falloff": "plain", "pick": "random"}


def handler(loop: bool = False) -> tuple[Pack, object]:
    image, samples = bank_image(loop)
    made = Source(image, source().identity)
    voices = {5: [Voice(0, -100, -3, 3)], 6: []}
    return Pack("fix", made, "test", "1"), cue_handler(lambda s: (Bank(s.data, 0, 0x100, samples), lambda k: voices[k]))


ENTRY = {"file": "audio/turok.json", "to": "data/fix/cue-table.json"}


class Decode(unittest.TestCase):
    def test_frames(self) -> None:
        self.assertEqual(vadpcm(FRAME_DATA, 2, BOOK), DECODED)
        with self.assertRaises(SourceError):
            vadpcm(b"\x01" + FRAME_DATA[1:], 2, BOOK)
        with self.assertRaises(SourceError):
            vadpcm(FRAME_DATA[:-1], 2, BOOK)

    def test_wav(self) -> None:
        image, samples = bank_image()
        bank = Bank(image, 0, 0x100, samples)
        with wave.open(io.BytesIO(bank.wav(bank.sound(0)))) as file:
            self.assertEqual((file.getframerate(), file.getsampwidth(), file.getnframes()), (22050, 2, 32))
        self.assertFalse(bank.empty(0))
        with self.assertRaises(SourceError):
            bank.sound(1)
        silent = bytearray(image)
        silent[0x64:0x68] = bytes(4)
        self.assertTrue(Bank(bytes(silent), 0, 0x100, samples).empty(0))

    def test_loop_state_must_match(self) -> None:
        image, samples = bank_image(loop=True, state=100)
        bank = Bank(image, 0, 0x100, samples)
        self.assertEqual(bank.sound(0).loop, (0, 32))
        with self.assertRaises(SourceError):
            bank.wav(bank.sound(0))

    def test_effect_variants_and_presets(self) -> None:
        data = effect_file([9, 9, 9], [layer(1, cents=-50), b"", layer(2, preset=0, cents=-50)])
        effects = Effects(data, 0)
        self.assertEqual(effects.voices(9), [Voice(1, -50, -30, 30), Voice(2, -700, -30, 30)])
        self.assertEqual(effects.voices(8), [])

    def test_first_game_layers(self) -> None:
        row = struct.pack(">H18x", 7) + struct.pack(">f", -1400.0)[:2] + bytes(10)
        voices = Voices({3: plain_table(32, [row, row])})
        self.assertEqual(voices(3), [Voice(7, -1400, 0, 0)])
        with self.assertRaises(SourceError):
            voices(4)


class Catalogs(unittest.TestCase):
    def test_rows_and_wav(self) -> None:
        pack, handle = handler()
        handle(pack, ENTRY, catalog([cue("swim", 5), cue("splash", 5)]))
        handle(pack, ENTRY, catalog([cue("jump", 5)], owner="other"))
        rows = json.loads(pack.files["data/fix/cue-table.json"])["cues"]
        self.assertEqual([r["cue"] for r in rows], ["swim", "splash", "jump"])
        self.assertEqual((rows[0]["falloff"], rows[0]["cents"], rows[0]["path"]), (2, -100, "audio/fix/0000.wav"))
        self.assertEqual(sorted(pack.files), ["audio/fix/0000.wav", "data/fix/cue-table.json"])
        self.assertEqual(len(pack.finish()["files"]["data/fix/cue-table.json"]["sources"]), 2)

    def test_the_table_names_each_owner_with_its_missing_cues(self) -> None:
        pack, handle = handler()
        handle(pack, ENTRY, catalog([cue("swim", 5)]))
        handle(pack, ENTRY, catalog([], owner="quiet"))
        owners = json.loads(pack.files["data/fix/cue-table.json"])["owners"]
        self.assertEqual([(o["owner"]["id"], len(o["missing"])) for o in owners], [("turok", 10), ("quiet", 11)])
        self.assertNotIn("swim", owners[0]["missing"])
        with self.assertRaisesRegex(SourceError, "two catalogs"):  # also when the first one holds no sound
            handle(pack, ENTRY, catalog([], owner="quiet"))

    def test_refusals(self) -> None:
        bad = [
            catalog([cue("swim", 6)]), catalog([], sha="0" * 64),
            catalog([cue("swim", 5)]).replace(b'"footstep", ', b""),
            catalog([cue("swim", 5)]).replace(b'"sfx"', b'"music"'),
        ]
        for data in bad:
            pack, handle = handler()
            with self.assertRaises(SourceError):
                handle(pack, ENTRY, data)
        pack, handle = handler()
        handle(pack, ENTRY, catalog([cue("swim", 5)]))
        with self.assertRaises(SourceError):
            handle(pack, ENTRY, catalog([cue("swim", 5)]))

    def test_every_pack_has_an_index_and_a_handler_for_each_overlay_in_it(self) -> None:
        offered = converters()
        self.assertEqual(sorted(offered), sorted(p.name for p in OVERLAYS.iterdir()))
        for name, converter in offered.items():
            kinds = {entry["kind"] for entry, _ in read_overlays(OVERLAYS / name)}
            self.assertLessEqual(kinds - {"place"}, set(converter.handlers), name)

    def test_repository_catalogs_apply(self) -> None:
        for name in ("turok1", "turok2", "turok3"):
            entries = [(e, d) for e, d in read_overlays(OVERLAYS / name) if e["kind"] == "cues"]
            sha = entries[0][0]["base"]["sha256"]
            image, samples = bank_image()
            pack = Pack(name, Source(image, {"kind": "n64-z64", "size": len(image), "sha256": sha}), "test", "1")
            asked: list[int] = []

            def voices(key: int, asked: list[int] = asked) -> list[Voice]:
                asked.append(key)
                return [Voice(0, 0, 0, 0)]

            def opened(s: Source, at: int = samples, find: Callable[[int], list[Voice]] = voices) -> tuple[Bank, Any]:
                return Bank(s.data, 0, 0x100, at), find

            handle = cue_handler(opened)
            for entry, data in entries:  # the other kinds need the converted files of the real source
                handle(pack, entry, data)
            rows = json.loads(pack.files[f"data/{name}/cue-table.json"])["cues"]
            found = [(r["owner"]["id"], r["cue"]) for r in rows]
            catalogs = [json.loads(data) for _, data in entries]
            named = [(c["owner"]["id"], row["cue"], row["source"]["key"]) for c in catalogs for row in c["cues"]]
            self.assertEqual(found, [(owner, cue) for owner, cue, _ in named])
            self.assertEqual(asked, [key for _, _, key in named])
            pack.finish()
            self.assertTrue(all(sha256(data) == entry["sha256"] for entry, data in entries))


if __name__ == "__main__":
    unittest.main()
