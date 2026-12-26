"""The files of the baked light and the probes in the air, read back as the game reads them."""

import hashlib
import json
import struct
import unittest
from array import array
from typing import Any

from core import SourceError
from core.files import read_png
from core.light_air import SIDES, Air, _Measure, measure
from core.light_files import WHOLE_LEVEL, Piece, corners, probes, write
from core.light_layers import Layers, Light, Placed, Sun, bake, channels
from core.raybake import WIDTH, Settings
from tests.test_light_bake import IMAGE, files_of, grate, room

BAKED = {"texels_per_metre": 1.0, "rays": 32, "bounces": 1}
LAMP = Light("lamp", (5.0, 4.0, 5.0), (1.0, 0.5, 0.0), 10.0, 0.2, 40.0, True, True, None, -1.0, -1.0)
LIGHTS = Placed([Sun("sun", (0.5, 0.5, 1.0), (0.0, -1.0, 0.0), 0.5)], [LAMP], (0.2, 0.2, 0.4), (0.3, 0.2, 0.1), 3.0, 1.0, {})
FLOOR = Piece(0, 4, 7, 0, 6, False)
SLAB = Piece(1, 0, 9, 2, 12, True)


def baked(lights: Placed = LIGHTS) -> tuple[Any, Layers]:
    data, document = files_of(room())
    given = data, document, {IMAGE: grate()}, lights, BAKED
    return given, bake(*given, processes=1)


class Corners(unittest.TestCase):
    def test_a_corner_is_named_by_its_piece_and_its_place(self) -> None:
        layers = baked()[1]
        data = corners([FLOOR, SLAB], layers.corners)
        magic, version, pieces, count = struct.unpack_from("<4s3I", data)
        self.assertEqual((b"MTBL", 1, 2, 18), (magic, version, pieces, count))
        self.assertEqual((0, 4, 7, 0, 0, 6), struct.unpack_from("<6I", data, 16))
        self.assertEqual((1, 0, 9, 2, 6, 12), struct.unpack_from("<6I", data, 40))
        read = struct.unpack_from("<36f", data, 64)
        given = struct.unpack_from("<36f", layers.corners, 12)
        self.assertEqual(given[:12], read[:12])
        # a turned piece gets back the order of its model: the second and the third corner of each face change places
        self.assertEqual(given[12:14] + given[16:18] + given[14:16], read[12:18])
        self.assertTrue(all(0 < v < 1 for v in read))
        self.assertEqual(len(data), 64 + 8 * 18)

    def test_pieces_that_do_not_fill_the_bake_are_refused(self) -> None:
        layers = baked()[1]
        for wrong in ([FLOOR], [FLOOR, SLAB, SLAB], [Piece(0, 0, 0, 0, 17, False), Piece(0, 0, 0, 0, 1, False)]):
            with self.assertRaisesRegex(SourceError, "corners"):
                corners(wrong, layers.corners)


class Probes(unittest.TestCase):
    def air(self, lights: Placed = LIGHTS, step: float = 2.0) -> Air:
        given, layers = baked(lights)
        return measure(*given, layers, step, 1)

    def test_a_probe_sees_the_sky_above_and_the_level_below(self) -> None:
        air = self.air()
        self.assertEqual((5, 1, 5), air.count)
        open_air = air.probes[4]  # beside the slab
        self.assertIsNotNone(open_air)
        assert open_air
        up, down = SIDES.index((0.0, 1.0, 0.0)), SIDES.index((0.0, -1.0, 0.0))
        self.assertAlmostEqual(0.2, open_air[0][up][0])
        self.assertEqual([0.0, 0.0, 0.0], open_air[0][down])
        self.assertGreater(open_air[1][down][0], open_air[1][up][0])  # the lit floor gives light back
        under = air.probes[0]
        assert under
        self.assertLess(under[0][up][0], open_air[0][up][0])  # the slab holds the sky off

    def test_a_thin_plate_is_no_wall_and_a_probe_in_a_wall_is_not_valid(self) -> None:
        air = self.air()
        self.assertTrue(all(air.probes))  # also those below the slab, whose two faces lie in one place
        data, document = files_of(room())
        level = _Measure((data, document, {IMAGE: grate()}, Settings(1.0, 16, 0, LIGHTS.sky, 3.0), LIGHTS), array("d"))
        # the floor has one face, so below it a probe sees the back of a surface and above it the front
        self.assertEqual([True, False], [level.lit.inside((5.0, y, 5.0)) for y in (-1.0, 1.0)])
        lost = Air(air.origin, 2.0, (1, 1, 2), [None, air.probes[0]])
        data = probes(lost)
        self.assertEqual((b"MTLP", 1), struct.unpack_from("<4sI", data))
        self.assertEqual((1, 1, 2), struct.unpack_from("<3I", data, 32))
        self.assertEqual(bytes(37), data[52:89])
        self.assertEqual((1, 52 + 2 * 37), (data[89], len(data)))
        with self.assertRaisesRegex(SourceError, "in a wall"):
            probes(Air(air.origin, 2.0, (1, 1, 1), [None]))

    def test_the_stored_light_reads_back(self) -> None:
        air = self.air()
        data = probes(air)
        sky, bounce = struct.unpack_from("<2f", data, 44)
        first = air.probes[0]
        assert first
        for side in range(6):
            for k in range(3):
                self.assertAlmostEqual(first[0][side][k], sky * (data[53 + 3 * side + k] / 255) ** 2, delta=0.005 * sky + 0.001)
                stored = bounce * (data[71 + 3 * side + k] / 255) ** 2
                self.assertAlmostEqual(first[1][side][k], stored, delta=0.005 * bounce + 0.001)


class Files(unittest.TestCase):
    def test_a_reader_gets_back_the_light_of_the_bake(self) -> None:
        given, layers = baked()
        chosen = channels(layers)
        self.assertEqual({"lamp": "r", "sun": "g"}, chosen)
        air = measure(*given, layers, 2.0, 1)
        read = {"levels/0000/scene_index.bin": b"scene"}
        files = write("levels/x/0000", "textures/x/0000", "ragewars:0000", b"profile", read, [FLOOR, SLAB], layers, chosen,
                      air, 1.5, 1.0, 0.9)
        names = ["light_profile.json", "baked_light.bin", "light_probes.bin", "baked_light.json"]
        pictures = ["lamps", "sky", "bounce", "visibility"]
        self.assertEqual({f"levels/x/0000/{n}" for n in names} | {f"textures/x/0000_{n}.png" for n in pictures}, set(files))
        document = json.loads(files["levels/x/0000/baked_light.json"])
        self.assertEqual("motech.baked-light/1", document["schema"])
        self.assertEqual(hashlib.sha256(b"scene").hexdigest(), document["source"]["levels/0000/scene_index.bin"])
        self.assertEqual(hashlib.sha256(files["levels/x/0000/light_profile.json"]).hexdigest(), document["profile"])
        for part, row in document["parts"].items():
            width, height, pixels = read_png(files[row["image"]])
            self.assertEqual((WIDTH, layers.height), (width, height))
            for texel in layers.texels:
                for k in range(3):
                    stored = row["scale"] * (pixels[4 * texel + k] / 255) ** 2
                    self.assertAlmostEqual(layers.parts[part][3 * texel + k], stored, delta=0.005 * row["scale"] + 0.001)
        pixels = read_png(files[document["visibility"]["image"]])[2]
        for name, channel in chosen.items():
            for texel in layers.texels:
                share = pixels[4 * texel + "rgba".index(channel)] / 255
                self.assertAlmostEqual(layers.visibility[name][texel], share, delta=0.002)
        self.assertEqual(0xFFFFFFFF, WHOLE_LEVEL)


if __name__ == "__main__":
    unittest.main()
