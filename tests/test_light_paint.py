"""Painted lights on walls that are built in code: which triangles and which tile a place names, and what is refused."""

import hashlib
import json
import unittest
from typing import Any

from core import SourceError
from core.files import png, read_png
from core.light_files import Piece
from core.light_paint import document, pictures, spot, wall
from core.rays import Face
from tools.ragewars_paint import KITS, kit, places_of

UP = ((0.0, 1.0, 0.0),) * 3


def square(x: float, y: float, instance: int, size: float = 2.0, tiles: float = 2.0, material: int = 0) -> list[Face]:
    """A floor that starts at x and 0, whose texture repeats `tiles` times along each side."""
    a, b, c, d = (x, y, 0.0), (x, y, size), (x + size, y, size), (x + size, y, 0.0)
    uv = {a: (0.0, 0.0), b: (0.0, tiles), c: (tiles, tiles), d: (tiles, 0.0)}
    return [Face(p, UP, tuple(uv[q] for q in p), material, instance, False) for p in ((a, b, c), (a, c, d))]


FACES = [*square(0, 0, 0), *square(0, 1, 0), *square(5, 0, 1)]  # two storeys in one piece, and a second piece
PIECES = [Piece(0, 7, 3, 0, 12, False), Piece(1, 2, 4, 1, 6, True)]
KIT = png(2, 2, bytes((9, 9, 9, 255)) * 4), png(2, 2, bytes((255, 255, 255, 255)) * 4)


def place(at: list[float], **other: Any) -> dict[str, Any]:
    return {"kit": "steel/grate", "at": at, "color": [1.0, 0.7, 0.5], "intensity": 0.2, **other}


def made(*places: dict[str, Any], **more: Any) -> dict[str, bytes]:
    return document("ragewars:0003", b"profile", FACES, PIECES, places, {"steel/grate": KIT, **more}, "textures/t/0003")


class Paint(unittest.TestCase):
    def test_a_place_names_its_wall_and_tile(self) -> None:
        self.assertEqual((1, (1, 0)), spot(FACES, (1.5, 0.01, 0.5)))
        self.assertEqual((2, (0, 1)), spot(FACES, (0.5, 1.0, 1.5)))
        self.assertEqual([(0, 2), (0, 2), (2, 2), (2, 2), (4, 2)], [wall(FACES, n) for n in range(5)])
        for at in ((1.0, 0.5, 1.0), (3.5, 0.0, 1.0)):
            with self.assertRaisesRegex(SourceError, "no wall is at"):
                spot(FACES, at)

    def test_another_texture_ends_a_wall(self) -> None:
        self.assertEqual((0, 2), wall([*square(0, 0, 0), *square(2, 0, 0, material=1)], 0))
        self.assertEqual((0, 4), wall([*square(0, 0, 0), *square(2, 0, 0)], 3))

    def test_the_list_counts_indices_inside_each_piece(self) -> None:
        files = made(place([0.5, 1.0, 1.5]), place([5.5, 0.0, 0.5]))
        value = json.loads(files.pop(""))
        self.assertEqual({"textures/t/0003_grate.png": KIT[0], "textures/t/0003_grate_glow.png": KIT[1]}, files)
        self.assertEqual(("motech.painted-light/1", "ragewars:0003", hashlib.sha256(b"profile").hexdigest()),
                         (value["schema"], value["level"], value["profile"]))
        first, second = value["paints"]
        self.assertEqual({"sector": 0, "prop": 7, "object": 3, "variant": 0}, first["piece"])
        self.assertEqual(([6, 6], [0, 1]), (first["indices"], first["tile"]))
        self.assertEqual({"sector": 1, "prop": 2, "object": 4, "variant": 1}, second["piece"])
        self.assertEqual(([0, 6], [0, 0]), (second["indices"], second["tile"]))
        self.assertEqual({"piece", "indices", "tile", "paint", "glow", "color", "intensity"}, set(first))

    def test_what_the_game_would_refuse_is_refused(self) -> None:
        other = png(4, 2, bytes(32)), KIT[1]
        for places, more, reason in (
                ([], {}, "1 to 32"), ([place([5.5, 0.0, 0.5])] * 33, {}, "1 to 32"),
                ([place([0.5, 0.0, 0.5]), place([1.5, 0.0, 1.5])], {}, "lies on the wall that"),
                ([place([0.5, 0.0, 0.5], kit="none")], {}, "no kit none"),
                ([place([0.5, 0.0, 0.5], kit="odd")], {"odd": other}, "one size"),
                ([place([0.5, 0.0, 0.5], color=[0, 0, 0])], {}, "not black"),
                ([place([0.5, 0.0, 0.5], intensity=1.5)], {}, "not black"),
                ([place([0.5, 0.0, 0.5]), place([5.5, 0.0, 0.5], kit="wood/grate")], {"wood/grate": KIT[1:] * 2}, "two kits")):
            with self.subTest(reason), self.assertRaisesRegex(SourceError, reason):
                made(*places, **more)


class Kits(unittest.TestCase):
    def test_each_kit_is_a_pair_and_glows_only_where_it_is_painted(self) -> None:
        names = sorted(p.relative_to(KITS).with_suffix("").as_posix() for p in KITS.rglob("*.json"))
        self.assertIn("steel/vent", names)
        for name in names:
            (wide, high, paint), (w, h, glow) = map(read_png, kit(name))
            self.assertEqual((wide, high), (w, h), name)
            clear = [n for n in range(wide * high) if not paint[4 * n + 3]]
            self.assertTrue(clear, f"{name}: a kit leaves some of the tile to the level")
            self.assertFalse(any(paint[4 * n + k] for n in clear for k in range(3)) or any(glow[4 * n] for n in clear), name)
            self.assertTrue(any(glow), name)

    def test_a_kit_is_read_from_its_text(self) -> None:
        text = {"about": "a", "inks": {"A": [1, 2, 3]}, "paint": ["A.", ".."], "glow": ["ff..", "...."]}
        paint, glow = map(read_png, pictures(text))
        self.assertEqual((2, 2, bytes((1, 2, 3, 255)) + bytes(12)), paint)
        self.assertEqual((2, 2, bytes((255, 255, 255, 255)) + bytes((0, 0, 0, 255)) * 3), glow)
        for change, reason in (({"paint": ["AB", ".."]}, "no ink B"), ({"paint": ["A.", "."]}, "one length"),
                               ({"glow": ["ff.."]}, "one length"), ({"more": 1}, "holds about")):
            with self.assertRaisesRegex(SourceError, reason):
                pictures(text | change)

    def test_a_places_file_of_another_form_is_refused(self) -> None:
        good = {"schema": "motech.paint-places/1", "level": "ragewars:0000", "profile": "0" * 64, "places": [place([0, 0, 0])]}
        self.assertEqual(good, places_of(json.dumps(good).encode()))
        for change in ({"schema": "x"}, {"level": "turok1:0000"}, {"places": [{"kit": "steel/grate"}]}, {"more": 1}):
            with self.assertRaises(SourceError):
                places_of(json.dumps(good | change).encode())
        with self.assertRaisesRegex(SourceError, "no kit"):
            kit("../secret")
